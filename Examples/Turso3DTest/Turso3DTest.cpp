// For conditions of distribution and use, see copyright notice in License.txt

#include "App.h"
#include "Turso3D.h"
#include "Audio/Audio.h"
#include "Audio/AudioFile.h"
#include "Audio/AudioSource.h"
#include "Base/DebugNew.h"
#include "Base/Timer.h"
#include "Base/ThreadUtils.h"
#include "Base/Tasks.h"
#include "Gfx/Gfx.h"
#include "Gfx/IndexBuffer.h"
#include "Gfx/VertexBuffer.h"
#include "Gfx/Shader.h"
#include "Gfx/ShaderProgram.h"
#include "Gfx/Texture.h"
#include "Gfx/UniformBuffer.h"
#include "Input/Input.h"
#include "IO/File.h"
#include "IO/FS.h"
#include "IO/Log.h"
#include "Math/Random.h"
#include "Physics/PhysicsWorld.h"
#include "Physics/RigidBody.h"
#include "Render/Animation.h"
#include "Render/AnimatedModel.h"
#include "Render/AnimationState.h"
#include "Render/BillboardSet.h"
#include "Render/Camera.h"
#include "Render/DebugRenderer.h"
#include "Render/GLTFFile.h"
#include "Render/Light.h"
#include "Render/LightEnvironment.h"
#include "Render/Material.h"
#include "Render/Model.h"
#include "Render/OcclusionBuffer.h"
#include "Render/Octree.h"
#include "Render/ParticleEmitter.h"
#include "Render/PlanarReflection.h"
#include "Render/ShadowMap.h"
#include "Render/StaticModel.h"
#include "Render/View.h"
#include "Render/ViewRenderer.h"
#include "Resource/Cache.h"
#include "Resource/Image.h"
#include "Scene/Logic.h"
#include "Scene/Node.h"
#include "Scene/Scene.h"
#include "UI/UI.h"

#include <SDL3/SDL.h>
#include <tracy/Tracy.hpp>

uint32_t TYPEID_ROTATOR = TYPEID_APP_LOGIC;
uint32_t TYPEID_WALKER = TYPEID_APP_LOGIC + 1;

Quaternion rotQuat;

class Rotator : public Logic
{
    OBJECT(TYPEID_ROTATOR, Rotator);

    static void Register()
    {
        RegisterType<Rotator>();
        CopyBaseAttributes<Rotator, Logic>();
    }

    void Init() override
    {
        SetUpdateMode(UPDATE_WORKER_POST);
    }

    void PostUpdate(uint32_t /*threadIndex*/, float /*dt*/) override
    {
        GetNode()->SetRotation(rotQuat);
    }
};

class Walker : public Logic
{
    OBJECT(TYPEID_WALKER, Walker);

public:
    Walker() :
        model(nullptr)
    {
    }

    static void Register()
    {
        RegisterType<Walker>();
        CopyBaseAttributes<Walker, Logic>();
    }

    void Init() override
    {
        model = GetNode()->FindComponent<AnimatedModel>();
        if (!model)
            return;

        // On load the model will already have animationstates
        if (!model->NumAnimationStates())
        {
            AnimationState* state = model->AddAnimationState(Cache::Load<Animation>("Agent.glb#Walk"));
            if (state)
            {
                state->SetWeight(1.0f);
                state->SetLooped(true);
            }
        }

        SetUpdateMode(UPDATE_WORKER_POST);
    }

    void PostUpdate(uint32_t /*threadIndex*/, float dt) override
    {
        if (!model)
            return;

        Node* node = GetNode();
        node->Translate(Vector3::FORWARD * 2.0f * dt);

        // Rotate to avoid going outside the plane
        Vector3 pos = node->Position();
        if (pos.x < -45.0f || pos.x > 45.0f || pos.z < -45.0f || pos.z > 45.0f)
            node->Yaw(45.0f * dt);

        model->Update(dt);
    }

    AnimatedModel* model;
};

// Retro square wave arpeggio for the audio synthesis callback example. Only accessed from the audio mixing thread once playing
struct ArpeggioSynth
{
    static const uint32_t FREQUENCY = 44100;

    uint32_t operator () (float* dest, uint32_t numFrames)
    {
        static const float notes[] = { 261.63f, 329.63f, 392.00f, 523.25f, 392.00f, 329.63f };
        const uint32_t noteFrames = FREQUENCY / 8;

        for (uint32_t i = 0; i < numFrames; ++i)
        {
            float noteFreq = notes[noteIndex];
            dest[i] = (phase < 0.5f ? 0.15f : -0.15f);
            phase += noteFreq / FREQUENCY;
            if (phase >= 1.0f)
                phase -= 1.0f;

            if (++noteFramePos >= noteFrames)
            {
                noteFramePos = 0;
                noteIndex = (noteIndex + 1) % (sizeof(notes) / sizeof(notes[0]));
            }
        }

        // Never ends: always return the full amount
        return numFrames;
    }

    float phase = 0.0f;
    uint32_t noteIndex = 0;
    uint32_t noteFramePos = 0;
};

class Turso3DTest : public App
{
public:
    bool Init(const std::vector<std::string>& args) override
    {
        RegisterObjects();
        Rotator::Register();
        Walker::Register();

        // Gfx::Init() will also init UI and Input
        if (!Gfx::Init("Turso3DTest", IntVector2(1920, 1080)))
            return false;

        if (!Args::Contains(args, "-nothreads"))
            Tasks::Init(12);

        Cache::AddSearchDir(FS::ExecutableDir() + "Data");
        Audio::Init();
        Input::SetMouseRelative(true);

        scene = Scene::Allocate();
        renderer = new ViewRenderer();
        shadowMap.Init(1024, 2048, FMT_D16);

        CreateBeep();

        synthSource.SetPositional(true);
        synthSource.SetPosition(Vector3(0.0f, 1.0f, 0.0f));
        synthSource.SetAttenuation(10.0f, 1000.0f);

        // Create the second scene preset custom material here once and store to cache so it can be referred to in scene serialization correctly
        customMat = Material::DefaultMaterial()->Clone();
        customMat->SetUniform("matDiffColor", Vector4(0.75f, 0.35f, 0.0f, 1.0f));
        customMat->SetUniform("matSpecColor", Vector4(0.75f / 3.0f, 0.35f / 3.0f, 0.0f, 1.0f));
        customMat->SetName("LightBrown");
        Cache::Store(customMat);

        CreateScenePreset(0);
        frameTimer.Reset();

        return true;
    }

    bool RunFrame() override
    {
        float dt = frameTimer.ElapsedUSec(true) * 0.000001f;
        if (dt > 0.1f)
            dt = 0.1f;

        Input::Update();

        // Tab toggles the settings UI. While shown, the mouse is freed from relative mode
        if (Input::KeyPressed(SDLK_TAB) && !UI::WantCaptureKeyboard())
        {
            showUI = !showUI;
            Input::SetMouseRelative(!showUI);
        }

        if (showUI)
        {
            ImGui::SetNextWindowPos(ImVec2(10.0f, 10.0f), ImGuiCond_FirstUseEver);
            if (ImGui::Begin("Settings", &showUI, ImGuiWindowFlags_AlwaysAutoResize))
            {
                ImGui::Text("%.1f FPS (%.2f ms)", ImGui::GetIO().Framerate, 1000.0f / ImGui::GetIO().Framerate);
                ImGui::Separator();
                if (ImGui::Button("Preset 1"))
                    CreateScenePreset(0);
                ImGui::SameLine();
                if (ImGui::Button("Preset 2"))
                    CreateScenePreset(1);
                ImGui::SameLine();
                if (ImGui::Button("Preset 3"))
                    CreateScenePreset(2);
                ImGui::SameLine();
                if (ImGui::Button("Preset 4"))
                    CreateScenePreset(3);
                ImGui::Combo("Shadows", &shadowMode, "None\0Low\0High\0");
                if (ImGui::Checkbox("SSAO", &ssao))
                    scene->GetLightEnvironment()->SetSSAO(ssao);

                ImGui::Checkbox("Multisample", &multisample);
                ImGui::Checkbox("Animate", &animate);
                bool instancedSkinning = PerObjectData::InstancedSkinning();
                if (ImGui::Checkbox("Instanced skinning", &instancedSkinning))
                    PerObjectData::SetInstancedSkinning(instancedSkinning);
                ImGui::Checkbox("Occlusion", &useOcclusion);
                ImGui::Checkbox("Octree debug", &octreeDebug);
                ImGui::Checkbox("Physics debug", &physicsDebug);
                ImGui::Checkbox("Occlusion debug", &occlusionDebug);
                ImGui::Checkbox("Shadow debug", &shadowDebug);
                ImGui::Checkbox("View stats", &viewStats);
                bool vsync = Gfx::VSync();
                if (ImGui::Checkbox("VSync", &vsync))
                    Gfx::SetVSync(vsync);

                ImGui::SeparatorText("Audio");
                if (ImGui::SliderFloat("Master gain", &masterGain, 0.0f, 1.0f))
                    Audio::SetMasterGain(masterGain);
                if (ImGui::Button("Beep"))
                    beepSource.Play(beep);
                if (ImGui::Checkbox("Synth at origin (3D)", &playSynth))
                {
                    if (playSynth)
                        synthSource.Play(ArpeggioSynth(), ArpeggioSynth::FREQUENCY);
                    else
                        synthSource.Stop();
                }
            }
            ImGui::End();

            // Closed from the window's close button
            if (!showUI)
                Input::SetMouseRelative(true);
        }

        if (Input::KeyPressed(SDLK_F1))
            CreateScenePreset(0);
        if (Input::KeyPressed(SDLK_F2))
            CreateScenePreset(1);
        if (Input::KeyPressed(SDLK_F3))
            CreateScenePreset(2);
        if (Input::KeyPressed(SDLK_F4))
            CreateScenePreset(3);

        if (Input::KeyPressed(SDLK_F))
            Gfx::SetFullScreen(Gfx::FullScreen() == WINDOWED ? BORDERLESS_FULLSCREEN : WINDOWED);
        if (Input::KeyPressed(SDLK_V))
            Gfx::SetVSync(!Gfx::VSync());
        if (Input::KeyPressed(SDLK_M))
            multisample = !multisample;
        if (Input::KeyPressed(SDLK_SPACE))
            animate = !animate;

        if (Input::KeyPressed(SDLK_1))
        {
            ++shadowMode;
            if (shadowMode > 2)
                shadowMode = 0;
        }

        if (Input::KeyPressed(SDLK_2))
        {
            ssao = !ssao;
            scene->GetLightEnvironment()->SetSSAO(ssao);
        }
        if (Input::KeyPressed(SDLK_3))
            useOcclusion = !useOcclusion;
        if (Input::KeyPressed(SDLK_4))
            octreeDebug = !octreeDebug;
        if (Input::KeyPressed(SDLK_5))
            physicsDebug = !physicsDebug;
        if (Input::KeyPressed(SDLK_6))
            occlusionDebug = !occlusionDebug;
        if (Input::KeyPressed(SDLK_7))
            shadowDebug = !shadowDebug;
        if (Input::KeyPressed(SDLK_8))
            viewStats = !viewStats;

        if (Input::KeyPressed(SDLK_F5))
        {
            File saveFile("Scene.json", FILE_WRITE);
            scene->SaveJSON(saveFile);
        }

        if (Input::KeyPressed(SDLK_F9))
        {
            File loadFile("Scene.json", FILE_READ);
            if (loadFile.IsOpen())
                scene->LoadJSON(loadFile);
        }

#ifndef __EMSCRIPTEN__
        if (Input::KeyPressed(SDLK_ESCAPE))
            return false;
#endif

        // Camera movement. Mouse look only when not using the UI
        IntVector2 mouseMove = Input::IsMouseRelative() ? Input::MouseMove() : IntVector2::ZERO;
        yaw += mouseMove.x * 0.1f;
        pitch += mouseMove.y * 0.1f;
        pitch = Clamp(pitch, -90.0f, 90.0f);
        cameraRot = Quaternion(pitch, yaw, 0.0f);

        float moveSpeed = (Input::KeyDown(SDLK_LSHIFT) || Input::KeyDown(SDLK_RSHIFT)) ? 50.0f : 5.0f;

        if (Input::KeyDown(SDLK_W))
            cameraPos += cameraRot * (Vector3::FORWARD * dt * moveSpeed);
        if (Input::KeyDown(SDLK_S))
            cameraPos += cameraRot * (Vector3::BACK * dt * moveSpeed);
        if (Input::KeyDown(SDLK_A))
            cameraPos += cameraRot * (Vector3::LEFT * dt * moveSpeed);
        if (Input::KeyDown(SDLK_D))
            cameraPos += cameraRot * (Vector3::RIGHT * dt * moveSpeed);
            
        // Mouse look is only active in relative mode. Don't shoot boxes when clicking on the UI
        if (animate && Input::MouseButtonPressed(SDL_BUTTON_LEFT) && !UI::WantCaptureMouse())
        {
            // Also want some other physical content in the scene, otherwise the box would just fall through the scene
            if (scene->GetPhysicsWorld()->NumRigidBodies())
            {
                Node* node = scene->CreateNode();
                node->SetTransform(camera.WorldPosition(), camera.WorldRotation(), 0.5f);
                
                RigidBody* body = node->CreateComponent<RigidBody>();
                body->SetMass(2.0f);
                body->SetBoxShape(Vector3::ONE);
                body->SetLinearVelocity(camera.WorldRotation() * Vector3(0.0f, 0.1f, 1.0f) * 15.0f);
                
                StaticModel* model = node->CreateComponent<StaticModel>();
                model->SetModel(Cache::Load<Model>("Box.mdl"));
                model->SetMaterial(Cache::Load<Material>("Stone.json"));
                model->SetCastShadows(true);
            }
        }

        // Update transforms and make sure the octree is current
        scene->Update(dt);

        camera.SetWorldTransform(cameraPos, cameraRot);
        Audio::SetListenerTransform(camera.WorldPosition(), camera.WorldRotation());
        camera.SetAspectRatio((float)Gfx::Width() / (float)Gfx::Height());

        // Update shadow mode related shader defines into all materials
        if (shadowMode != lastShadowMode)
        {
            Material::SetGlobalShaderDefines("", shadowMode > 1 ? "HQSHADOW" : "");
            lastShadowMode = shadowMode;
        }

        // Cull & collect drawcalls. Use occlusion if active, and collect rejected bounds when occlusion debug active
        view.Update(scene, &camera, shadowMode > 0 ? &shadowMap : nullptr, useOcclusion ? &occlusion : nullptr, occlusionDebug);

        // Raycast into the scene using the camera forward vector. If has a hit, draw a small debug sphere at the hit location
        {
            Ray cameraRay(camera.WorldPosition(), camera.WorldDirection());
            RaycastResult res = scene->GetOctree()->RaycastSingle(cameraRay, M_MAX_FLOAT, true);
            if (res.drawable)
                debug.AddSphere(Sphere(res.position, 0.05f), Color::WHITE, true);
        }

        // Collect debug geometry before animating next frame and rendering current, after camera position is current
        debug.SetView(&camera);
        if (octreeDebug)
            scene->GetOctree()->RenderDebug(&debug);
        if (physicsDebug)
            scene->GetPhysicsWorld()->RenderDebug(&debug);

        // Debug draw occluders and rejected bounds when occlusion debug selected
        if (occlusionDebug)
            occlusion.RenderOccluderDebug(&debug, view.OccludedBounds());

        if (animate)
        {
            // Precalculate quaternion for the huge object count test for fastest update
            rotAngle += 100.0f * dt;
            rotQuat = Quaternion(rotAngle, Vector3::ONE);

            // Update physics and logic threaded updates on the background while rendering
            scene->PostUpdate(dt);
        }

        // Use higher bias for the larger shadow sampling kernel to reduce artifacts
        float biasMul = shadowMode > 1 ? 1.25f : 1.0f;
        
        // Render the shadow maps, linked reflection views and finally the main view. Use a backbuffer blit when necessary (SSAO)
        renderer->Render(nullptr, &view, &debug, multisample ? 4 : 1, biasMul, biasMul);

        // The occlusion & shadow debug are just 2D overlays and don't depend on depth, so they can be done after ViewRenderer blit (when using SSAO) has already been performed
        IntVector2 pixelSize = Gfx::RenderSize();
        int debugViewHeight = pixelSize.y / 4;

        if (shadowDebug)
            shadowMap.RenderDebug(IntRect(pixelSize.x - 3 * debugViewHeight, pixelSize.y - debugViewHeight, pixelSize.x, pixelSize.y));
        if (occlusionDebug)
        {
            float occlusionAspectRatio = (float)occlusion.Width() / (float)occlusion.Height();
            occlusion.RenderDebug(IntRect(0, pixelSize.y - debugViewHeight, (int)(occlusionAspectRatio * debugViewHeight), pixelSize.y), camera.NearClip(), camera.FarClip(), camera.IsOrthographic());
        }

        if (viewStats)
        {
            ImDrawList* list = ImGui::GetBackgroundDrawList();
            list->AddText(ImVec2(8, 8), IM_COL32(255, 255, 0, 255), view.CombinedStatsString().c_str());
        }

        UI::Render();

        // This will also wait for leftover threaded scene post-update work
        Gfx::Present();

        FrameMark;

        return !Input::ShouldExit();
    }

    void Uninit() override
    {
        scene.Reset();
        renderer.Reset();
        Cache::Uninit();
        Audio::Uninit();
        Tasks::Uninit();
        Gfx::Uninit();
    }

private:
    // Create a short decaying sine beep as 16-bit PCM, as an example of defining an audio file from data
    void CreateBeep()
    {
        const uint32_t frequency = 44100;
        const uint32_t numFrames = frequency / 4;
        std::vector<int16_t> samples(numFrames);

        for (uint32_t i = 0; i < numFrames; ++i)
        {
            float t = (float)i / frequency;
            float envelope = 1.0f - (float)i / numFrames;
            samples[i] = (int16_t)(sinf(t * 880.0f * 2.0f * M_PI) * envelope * 0.3f * 32767.0f);
        }

        beep = AudioFile::Allocate();
        beep->Define(samples.data(), samples.size() * sizeof(int16_t), frequency, 1, 16);
    }

    void CreateRagdollBone(Node* node, const std::string& boneName, bool useCapsule, const Vector3& size, const Vector3& position,
        const Quaternion& rotation)
    {
        // Find the correct child scene node recursively
        Node* boneNode = node->FindChild(boneName, true);
        if (!boneNode)
        {
            LOGWARNING("Could not find bone " + boneName + " for ragdoll");
            return;
        }

        RigidBody* body = boneNode->CreateComponent<RigidBody>();
        // Set mass to make movable
        body->SetMass(size.Length() * 2.0f);
        if (useCapsule)
            body->SetCapsuleShape(size, position, rotation);
        else
            body->SetBoxShape(size, position, rotation);
    }

    void CreateRagdollConstraint(Node* node, const std::string& boneName, const std::string& parentName, bool useSwingTwist,
        const Vector3& axis, const Vector3& parentAxis, const Vector2& highLimit, const Vector2& lowLimit,
        bool disableCollision = true)
    {
        Node* boneNode = node->FindChild(boneName, true);
        Node* parentNode = node->FindChild(parentName, true);
        if (!boneNode || !parentNode)
        {
            LOGWARNING("Could not find bone " + boneName + " or its parent for ragdoll constraint");
            return;
        }

        RigidBody* body = boneNode->GetComponent<RigidBody>();
        RigidBody* parentBody = parentNode->GetComponent<RigidBody>();

        if (useSwingTwist)
            body->CreateSwingTwistConstraint(parentBody, Vector3::ZERO, axis, parentAxis, 45.0f, Min(lowLimit.x, lowLimit.y), Max(highLimit.x, highLimit.y), 0.0f, !disableCollision);
        else
            body->CreateHingeConstraint(parentBody, Vector3::ZERO, axis, parentAxis, Min(lowLimit.x, lowLimit.y), Max(highLimit.x, highLimit.y), !disableCollision);
    }

    void CreateScenePreset(int preset)
    {
        view.ResetLastBounds();
        scene->Clear();

        SetRandomSeed(1);

        LightEnvironment* lightEnvironment = scene->GetLightEnvironment();
        lightEnvironment->SetFogStart(DEFAULT_FOG_START);
        lightEnvironment->SetFogEnd(DEFAULT_FOG_END);
        lightEnvironment->SetFogColor(DEFAULT_FOG_COLOR);
        lightEnvironment->SetAmbientColor(DEFAULT_AMBIENT_COLOR);

        // Preset 0: occluders, static meshes and many local shadowcasting lights in addition to ambient light
        if (preset == 0)
        {
            lightEnvironment->SetAmbientColor(Color(0.3f, 0.3f, 0.3f));
            camera.SetFarClip(1000.0f);

            for (int y = -48; y <= 48; ++y)
            {
                for (int x = -48; x <= 48; ++x)
                {
                    Node* node = scene->CreateNode();
                    node->SetPosition(Vector3(10.5f * x, -0.05f, 10.5f * y));
                    node->SetScale(Vector3(10.0f, 0.1f, 10.0f));

                    StaticModel* model = node->CreateComponent<StaticModel>();
                    model->SetModel(Cache::Load<Model>("Box.mdl"));
                    model->SetMaterial(Cache::Load<Material>("Stone.json"));
                }
            }

            for (int i = 0; i < 10000; ++i)
            {
                Node* node = scene->CreateNode();
                node->SetPosition(Vector3(Random() * 1000.0f - 500.0f, 0.0f, Random() * 1000.0f - 500.0f));
                node->SetScale(1.5f);

                StaticModel* model = node->CreateComponent<StaticModel>();
                model->SetModel(Cache::Load<Model>("Mushroom.mdl"));
                model->SetMaterial(Cache::Load<Material>("Mushroom.json"));
                model->SetCastShadows(true);
                model->SetMaxDistance(600.0f);
            }

            Vector3 quadrantCenters[] =
            {
                Vector3(-260.0f, 0.0f, -260.0f),
                Vector3(260.0f, 0.0f, -260.0f),
                Vector3(-260.0f, 0.0f, 260.0f),
                Vector3(260.0f, 0.0f, 260.0f),
            };

            std::vector<Light*> lights;

            for (int i = 0; i < 100; ++i)
            {
                Node* node = scene->CreateNode();

                Light* light = node->CreateComponent<Light>();
                light->SetLightType(LIGHT_POINT);
                light->SetCastShadows(true);
                Vector3 colorVec = 2.0f * Vector3(Random(), Random(), Random()).Normalized();
                light->SetColor(Color(colorVec.x, colorVec.y, colorVec.z, 0.5f));
                light->SetRange(30.0f);
                light->SetShadowMaxDistance(200.0f);
                light->SetMaxDistance(900.0f);

                Vector3 newPos;

                for (int retries = 30; retries > 0; --retries)
                {
                    newPos = quadrantCenters[i % 4] + Vector3(Random() * 440.0f - 220.0f, 10.0f, Random() * 440.0f - 220.0f);
                    bool posOk = true;

                    for (size_t j = 0; j < lights.size(); ++j)
                    {
                        if ((newPos - lights[j]->GetNode()->Position()).Length() < 70.0f)
                        {
                            posOk = false;
                            break;
                        }
                    }

                    if (posOk)
                        break;
                }

                node->SetPosition(newPos);
                lights.push_back(light);
            }

            {
                Node* node = scene->CreateNode();
                node->SetPosition(Vector3(0.0f, 25.0f, 0.0f));
                node->SetScale(Vector3(1008.f, 50.0f, 1.0f));

                StaticModel* model = node->CreateComponent<StaticModel>();
                model->SetModel(Cache::Load<Model>("Box.mdl"));
                model->SetMaterial(Cache::Load<Material>("Stone.json"));
                model->SetCastShadows(true);
                model->SetOccluder(true);
            }

            {
                Node* node = scene->CreateNode();
                node->SetPosition(Vector3(-50.0f, 25.0f, -1.0f));
                node->SetScale(Vector3(70.0f, 1.0f, 35.0f));
                node->SetRotation(Quaternion(-90.0f, Vector3::RIGHT));

                StaticModel* model = node->CreateComponent<StaticModel>();
                model->SetModel(Cache::Load<Model>("Plane.mdl"));

                PlanarReflection* reflection = node->CreateComponent<PlanarReflection>();
                reflection->SetRenderSize(IntVector2(1024, 512));
                reflection->SetReflectionAxis(Vector3::UP);
                // Modify the color tint in the cloned reflection material
                model->GetMaterial(0)->SetUniform("matDiffColor", Vector4(1.0f, 1.0f, 1.25f, 1.0f));
            }

            {
                Node* node = scene->CreateNode();
                node->SetPosition(Vector3(0.0f, 25.0f, 0.0f));
                node->SetScale(Vector3(1.0f, 50.0f, 1008.0f));

                StaticModel* model = node->CreateComponent<StaticModel>();
                model->SetModel(Cache::Load<Model>("Box.mdl"));
                model->SetMaterial(Cache::Load<Material>("Stone.json"));
                model->SetCastShadows(true);
                model->SetOccluder(true);
            }
        }
        // Preset 1: high number of animating cubes
        else if (preset == 1)
        {
            lightEnvironment->SetFogColor(Color(0.3f, 0.3f, 0.3f));
            lightEnvironment->SetFogStart(300.0f);
            lightEnvironment->SetFogEnd(500.0f);
            camera.SetFarClip(500.0f);

            for (int y = -125; y <= 125; ++y)
            {
                for (int x = -125; x <= 125; ++x)
                {
                    Node* node = scene->CreateNode();
                    node->SetPosition(Vector3(x * 0.3f, 0.0f, y * 0.3f));
                    node->SetScale(0.25f);

                    StaticModel* model = node->CreateComponent<StaticModel>();
                    model->SetModel(Cache::Load<Model>("Box.mdl"));
                    model->SetMaterial(customMat);

                    node->CreateComponent<Rotator>();
                }
            }

            {
                Node* node = scene->CreateNode();
                node->SetRotation(Quaternion(45.0f, 45.0f, 0.0f));

                Light* light = node->CreateComponent<Light>();
                light->SetLightType(LIGHT_DIRECTIONAL);
                light->SetColor(Color(1.0f, 1.0f, 1.0f, 0.5f));
            }
        }
        // Preset 2: skinned characters with directional light shadows
        else if (preset == 2)
        {
            lightEnvironment->SetFogColor(Color(0.5f, 0.5f, 0.75f));
            lightEnvironment->SetFogStart(300.0f);
            lightEnvironment->SetFogEnd(500.0f);
            camera.SetFarClip(500.0f);

            {
                Node* node = scene->CreateNode();
                node->SetPosition(Vector3(0, -0.05f, 0));
                node->SetScale(Vector3(100.0f, 0.1f, 100.0f));

                StaticModel* model = node->CreateComponent<StaticModel>();
                model->SetModel(Cache::Load<Model>("Box.mdl"));
                model->SetMaterial(Cache::Load<Material>("Stone.json"));
                model->SetInstanced(false);
            }

            GLTFFile* gltf = Cache::Load<GLTFFile>("Agent.glb");
            for (int i = 0; gltf && i < 500; ++i)
            {
                const NodeDesc* root = gltf->FirstRootNode();
                if (root)
                {
                    Node* node = root->Instantiate(scene);
                    node->SetPosition(Vector3(Random() * 90.0f - 45.0f, 0.0f, Random() * 90.0f - 45.0f));
                    node->SetRotation(Quaternion(Random(360.0f), Vector3::UP));
                    node->CreateComponent<Walker>();
                }
            }

            {
                Node* node = scene->CreateNode();
                node->SetRotation(Quaternion(45.0f, 45.0f, 0.0f));

                Light* light = node->CreateComponent<Light>();
                light->SetLightType(LIGHT_DIRECTIONAL);
                light->SetCastShadows(true);
                light->SetColor(Color(1.0f, 1.0f, 1.0f, 1.0f));
                light->SetShadowMaxDistance(100.0f);
            }
        }
        // Preset 3: falling physics boxes + ragdoll test
        else if (preset == 3)
        {
            lightEnvironment->SetFogColor(Color(0.5f, 0.5f, 0.7f));
            lightEnvironment->SetFogStart(100.0f);
            lightEnvironment->SetFogEnd(300.0f);
            camera.SetFarClip(300.0f);

            {
                Node* node = scene->CreateNode();
                node->SetPosition(Vector3(0, -0.5f, 0));
                node->SetScale(Vector3(500.0f, 1.0f, 500.0f));

                RigidBody* body = node->CreateComponent<RigidBody>();
                body->SetBoxShape(Vector3::ONE);

                StaticModel* model = node->CreateComponent<StaticModel>();
                model->SetModel(Cache::Load<Model>("Box.mdl"));
                model->SetMaterial(Cache::Load<Material>("Stone.json"));
                model->SetInstanced(false);
            }

            for (int i = 0; i < 50; ++i)
            {
                Node* node = scene->CreateNode();
                node->SetPosition(Vector3(Random() * 400.0f - 200.0f, 0.0f, Random() * 400.0f - 200.0f));
                node->SetRotation(Quaternion(0.0f, Random() * 360.0f, 0.0f));
                node->SetScale(5.0f + Random() * 5.0f);

                RigidBody* body = node->CreateComponent<RigidBody>();
                // Use most accurate LOD to prevent objects "sinking" into the model
                body->SetTriangleShape(Cache::Load<Model>("Mushroom.mdl"), Vector3::ONE, 0);

                StaticModel* model = node->CreateComponent<StaticModel>();
                model->SetModel(Cache::Load<Model>("Mushroom.mdl"));
                model->SetMaterial(Cache::Load<Material>("Mushroom.json"));
                model->SetCastShadows(true);
            }

            for (int i = 0; i < 1000; ++i)
            {
                Node* node = scene->CreateNode();
                node->SetPosition(Vector3(0.0f, 2.0f * i + 100.0f, 0.0f));

                RigidBody* body = node->CreateComponent<RigidBody>();
                body->SetMass(1.0f);
                body->SetBoxShape(Vector3::ONE);

                StaticModel* model = node->CreateComponent<StaticModel>();
                model->SetModel(Cache::Load<Model>("Box.mdl"));
                model->SetMaterial(Cache::Load<Material>("Stone.json"));
                model->SetCastShadows(true);
            }

            {
                Node* node = scene->CreateNode();
                node->SetPosition(Vector3(0.0f, 0.0f, 5.0f));
                AnimatedModel* model = node->CreateComponent<AnimatedModel>();
                model->SetModel(Cache::Load<Model>("Jack.mdl"));
                model->SetCastShadows(true);

                // Create RigidBody & CollisionShape components to bones
                CreateRagdollBone(node, "Bip01_Pelvis", false, Vector3(0.3f, 0.2f, 0.25f), Vector3(0.0f, 0.0f, 0.0f),
                    Quaternion(0.0f, 0.0f, 0.0f));
                CreateRagdollBone(node, "Bip01_Spine1", false, Vector3(0.35f, 0.2f, 0.3f), Vector3(0.15f, 0.0f, 0.0f),
                    Quaternion(0.0f, 0.0f, 0.0f));
                CreateRagdollBone(node, "Bip01_L_Thigh", true, Vector3(0.175f, 0.45f, 0.175f), Vector3(0.25f, 0.0f, 0.0f),
                    Quaternion(0.0f, 0.0f, 90.0f));
                CreateRagdollBone(node, "Bip01_R_Thigh", true, Vector3(0.175f, 0.45f, 0.175f), Vector3(0.25f, 0.0f, 0.0f),
                    Quaternion(0.0f, 0.0f, 90.0f));
                CreateRagdollBone(node, "Bip01_L_Calf", true, Vector3(0.15f, 0.55f, 0.15f), Vector3(0.25f, 0.0f, 0.0f),
                    Quaternion(0.0f, 0.0f, 90.0f));
                CreateRagdollBone(node, "Bip01_R_Calf", true, Vector3(0.15f, 0.55f, 0.15f), Vector3(0.25f, 0.0f, 0.0f),
                    Quaternion(0.0f, 0.0f, 90.0f));
                CreateRagdollBone(node, "Bip01_Head", false, Vector3(0.2f, 0.2f, 0.2f), Vector3(0.1f, 0.0f, 0.0f),
                    Quaternion(0.0f, 0.0f, 0.0f));
                CreateRagdollBone(node, "Bip01_L_UpperArm", true, Vector3(0.15f, 0.35f, 0.15f), Vector3(0.1f, 0.0f, 0.0f),
                    Quaternion(0.0f, 0.0f, 90.0f));
                CreateRagdollBone(node, "Bip01_R_UpperArm", true, Vector3(0.15f, 0.35f, 0.15f), Vector3(0.1f, 0.0f, 0.0f),
                    Quaternion(0.0f, 0.0f, 90.0f));
                CreateRagdollBone(node, "Bip01_L_Forearm", true, Vector3(0.125f, 0.4f, 0.125f), Vector3(0.2f, 0.0f, 0.0f),
                    Quaternion(0.0f, 0.0f, 90.0f));
                CreateRagdollBone(node, "Bip01_R_Forearm", true, Vector3(0.125f, 0.4f, 0.125f), Vector3(0.2f, 0.0f, 0.0f),
                    Quaternion(0.0f, 0.0f, 90.0f));

                CreateRagdollConstraint(node, "Bip01_L_Thigh", "Bip01_Pelvis", true, Vector3::BACK, Vector3::FORWARD,
                    Vector2(45.0f, 45.0f), Vector2::ZERO);
                CreateRagdollConstraint(node, "Bip01_R_Thigh", "Bip01_Pelvis", true, Vector3::BACK, Vector3::FORWARD,
                    Vector2(45.0f, 45.0f), Vector2::ZERO);
                CreateRagdollConstraint(node, "Bip01_L_Calf", "Bip01_L_Thigh", false, Vector3::BACK, Vector3::BACK,
                    Vector2(90.0f, 0.0f), Vector2::ZERO);
                CreateRagdollConstraint(node, "Bip01_R_Calf", "Bip01_R_Thigh", false, Vector3::BACK, Vector3::BACK,
                    Vector2(90.0f, 0.0f), Vector2::ZERO);
                CreateRagdollConstraint(node, "Bip01_Spine1", "Bip01_Pelvis", false, Vector3::FORWARD, Vector3::FORWARD,
                    Vector2(45.0f, 0.0f), Vector2(-10.0f, 0.0f));
                CreateRagdollConstraint(node, "Bip01_Head", "Bip01_Spine1", true, Vector3::LEFT, Vector3::LEFT,
                    Vector2(0.0f, 30.0f), Vector2::ZERO);
                CreateRagdollConstraint(node, "Bip01_L_UpperArm", "Bip01_Spine1", true, Vector3::DOWN, Vector3::UP,
                    Vector2(45.0f, 45.0f), Vector2::ZERO, false);
                CreateRagdollConstraint(node, "Bip01_R_UpperArm", "Bip01_Spine1", true, Vector3::DOWN, Vector3::UP,
                    Vector2(45.0f, 45.0f), Vector2::ZERO, false);
                CreateRagdollConstraint(node, "Bip01_L_Forearm", "Bip01_L_UpperArm", false, Vector3::BACK, Vector3::BACK,
                    Vector2(90.0f, 0.0f), Vector2::ZERO);
                CreateRagdollConstraint(node, "Bip01_R_Forearm", "Bip01_R_UpperArm", false, Vector3::BACK, Vector3::BACK,
                    Vector2(90.0f, 0.0f), Vector2::ZERO);
            }

            {
                Node* node = scene->CreateNode();
                node->SetDirection(Vector3(0.6f, -1.0f, 0.8f));

                Light* light = node->CreateComponent<Light>();
                light->SetLightType(LIGHT_DIRECTIONAL);
                light->SetCastShadows(true);
                light->SetColor(Color(1.0f, 1.0f, 1.0f, 0.5f));
                light->SetShadowMaxDistance(100.0f);
            }
        }
    }

    HiresTimer frameTimer;
    AutoPtr<Scene> scene;
    AutoPtr<ViewRenderer> renderer;
    RefPtr<AudioFile> beep;
    RefPtr<Material> customMat;
    ShadowMap shadowMap;
    Camera camera;
    View view;
    OcclusionBuffer occlusion;
    DebugRenderer debug;
    AudioSource beepSource;
    AudioSource synthSource;
    bool playSynth = false;
    float masterGain = Audio::MasterGain();

    Vector3 cameraPos = Vector3(0.0f, 20.0f, -75.0f);
    Quaternion cameraRot = Quaternion::IDENTITY;
    float yaw = 0.0f;
    float pitch = 20.0f;
    float rotAngle = 0.0f;

    int shadowMode = 1;
    int lastShadowMode = -1;
    bool ssao = false;
    bool multisample = false;
    bool animate = true;
    bool useOcclusion = true;
    bool octreeDebug = false;
    bool physicsDebug = false;
    bool occlusionDebug = false;
    bool shadowDebug = false;
    bool viewStats = false;
    bool showUI = false;
};

IMPLEMENT_MAIN(Turso3DTest);
