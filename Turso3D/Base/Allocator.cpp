// For conditions of distribution and use, see copyright notice in License.txt

#include "Allocator.h"
#include "../IO/Log.h"

static AllocatorBlock* AllocatorGetBlock(AllocatorBlock* allocator, size_t nodeSize, size_t capacity)
{
    if (!capacity)
        capacity = 1;
    
    if (nodeSize < sizeof(AllocatorNode))
        nodeSize = sizeof(AllocatorNode);

    // Round up so that the free list next pointer of each node is aligned
    nodeSize = (nodeSize + alignof(AllocatorNode) - 1) & ~(alignof(AllocatorNode) - 1);

    AllocatorBlock* newBlock = reinterpret_cast<AllocatorBlock*>(new uint8_t[sizeof(AllocatorBlock) + capacity * nodeSize]);
    newBlock->nodeSize = nodeSize;
    newBlock->capacity = capacity;
    newBlock->free = nullptr;
    newBlock->next = nullptr;
    
    if (!allocator)
        allocator = newBlock;
    else
    {
        newBlock->next = allocator->next;
        allocator->next = newBlock;
    }
    
    // Initialize the nodes. Free nodes are always chained to the first (parent) allocator
    uint8_t* nodePtr = reinterpret_cast<uint8_t*>(newBlock) + sizeof(AllocatorBlock);
    allocator->free = reinterpret_cast<AllocatorNode*>(nodePtr);
    
    for (size_t i = 0; i < capacity - 1; ++i)
    {
        AllocatorNode* newNode = reinterpret_cast<AllocatorNode*>(nodePtr);
        newNode->next = reinterpret_cast<AllocatorNode*>(nodePtr + nodeSize);
        nodePtr += nodeSize;
    }
    // i == capacity - 1
    {
        AllocatorNode* newNode = reinterpret_cast<AllocatorNode*>(nodePtr);
        newNode->next = nullptr;
    }
    
    return newBlock;
}

AllocatorBlock* AllocatorInitialize(size_t nodeSize, size_t initialCapacity)
{
    AllocatorBlock* block = AllocatorGetBlock(nullptr, nodeSize, initialCapacity);
    return block;
}

void AllocatorUninitialize(AllocatorBlock* allocator)
{
    while (allocator)
    {
        AllocatorBlock* next = allocator->next;
        delete[] reinterpret_cast<uint8_t*>(allocator);
        allocator = next;
    }
}

void* AllocatorGet(AllocatorBlock* allocator)
{
    if (!allocator)
        return nullptr;
    
    if (!allocator->free)
    {
        // Free nodes have been exhausted. Allocate a new larger block
        size_t newCapacity = (allocator->capacity + 1) >> 1;
        AllocatorGetBlock(allocator, allocator->nodeSize, newCapacity);
        allocator->capacity += newCapacity;
    }
    
    // We should have new free node(s) chained
    AllocatorNode* freeNode = allocator->free;
    allocator->free = freeNode->next;
    
    return freeNode;
}

void AllocatorFree(AllocatorBlock* allocator, void* ptr)
{
    if (!allocator || !ptr)
        return;
    
    AllocatorNode* node = reinterpret_cast<AllocatorNode*>(ptr);
    
    // Chain the node back to free nodes
    node->next = allocator->free;
    allocator->free = node;
}
