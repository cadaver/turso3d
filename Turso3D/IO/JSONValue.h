// For conditions of distribution and use, see copyright notice in License.txt

#pragma once

#include <map>
#include <string>
#include <vector>

class JSONValue;
class Stream;

typedef std::vector<JSONValue> JSONArray;
typedef std::map<std::string, JSONValue> JSONObject;

enum JSONType
{
    JSON_NULL = 0,
    JSON_BOOL,
    JSON_NUMBER,
    JSON_STRING,
    JSON_ARRAY,
    JSON_OBJECT,
    MAX_JSON_TYPES
};

/// Aggregate of possible JSON primitive values.
struct JSONData
{
    union
    {
        char charValue;
        bool boolValue;
        double numberValue;
        void* objectValue;
    };
};

/// JSON value, being either a primitive, array or dictionary.
class JSONValue
{
    friend class JSONFile;

public:
    JSONValue();
    JSONValue(const JSONValue& value);
    JSONValue(bool value);
    JSONValue(int value);
    JSONValue(uint32_t value);
    JSONValue(float value);
    JSONValue(double value);
    JSONValue(const std::string& value);
    JSONValue(const char* value);
    JSONValue(const JSONArray& value);
    JSONValue(const JSONObject& value);
    ~JSONValue();

    JSONValue& operator = (const JSONValue& rhs);
    JSONValue& operator = (bool rhs);
    JSONValue& operator = (int rhs);
    JSONValue& operator = (uint32_t rhs);
    JSONValue& operator = (float rhs);
    JSONValue& operator = (double rhs);
    JSONValue& operator = (const std::string& value);
    JSONValue& operator = (const char* value);
    JSONValue& operator = (const JSONArray& value);
    JSONValue& operator = (const JSONObject& value);
    /// Return array element. Converts the value to an array first if necessary. The index must be within the array size.
    JSONValue& operator [] (size_t index);
    /// Return array element, or EMPTY if not an array. The index must be within the array size.
    const JSONValue& operator [] (size_t index) const;
    /// Return object member, creating it if necessary. Converts the value to an object first if necessary.
    JSONValue& operator [] (const std::string& key);
    /// Return object member, or EMPTY if not found or not an object.
    const JSONValue& operator [] (const std::string& key) const;
    bool operator == (const JSONValue& rhs) const;
    bool operator != (const JSONValue& rhs) const { return !(*this == rhs); }

    /// Parse from JSON text. Return true on success.
    bool FromString(const std::string& str);
    /// Parse from JSON text. Return true on success.
    bool FromString(const char* string);
    /// Read from the engine's binary JSON representation.
    void FromBinary(Stream& src);
    /// Append as JSON text to the destination string, with spacing as number of spaces per indent level.
    void ToString(std::string& dest, int spacing = 2, int indent = 0) const;
    /// Return as JSON text, with spacing as number of spaces per indent level.
    std::string ToString(int spacing = 2) const;
    /// Write in the engine's binary JSON representation.
    void ToBinary(Stream& dest) const;

    /// Append an array element. Converts the value to an array first if necessary.
    void Push(const JSONValue& value);
    /// Insert an array element. Converts the value to an array first if necessary.
    void Insert(size_t index, const JSONValue& value);
    /// Remove the last array element. No-op if not an array.
    void Pop();
    /// Remove an array element. No-op if not an array.
    void Erase(size_t pos);
    /// Resize array. Converts the value to an array first if necessary.
    void Resize(size_t newSize);
    /// Set an object member. Converts the value to an object first if necessary.
    void Insert(const std::pair<std::string, JSONValue>& pair);
    /// Remove an object member. No-op if not an object.
    void Erase(const std::string& key);
    /// Remove all elements of an array or object, retaining the type.
    void Clear();
    void SetEmptyArray();
    void SetEmptyObject();
    void SetNull();

    /// Return number of array elements or object members, or 0 for other types.
    size_t Size() const;
    /// Return whether array or object has no elements. Return false for other types.
    bool Empty() const;

    JSONType Type() const { return type; }
    bool IsNull() const { return type == JSON_NULL; }
    bool IsBool() const { return type == JSON_BOOL; }
    bool IsNumber() const { return type == JSON_NUMBER; }
    bool IsString() const { return type == JSON_STRING; }
    bool IsArray() const { return type == JSON_ARRAY; }
    bool IsObject() const { return type == JSON_OBJECT; }
    /// Return bool value, or false if not a bool. The other getters similarly return a default value on type mismatch.
    bool GetBool() const { return type == JSON_BOOL ? data.boolValue : false; }
    double GetNumber() const { return type == JSON_NUMBER ? data.numberValue : 0.0; }
    const std::string& GetString() const { return type == JSON_STRING ? *(reinterpret_cast<const std::string*>(data.objectValue)) : emptyString; }
    const JSONArray& GetArray() const { return type == JSON_ARRAY ? *(reinterpret_cast<const JSONArray*>(data.objectValue)) : emptyJSONArray; }
    const JSONObject& GetObject() const { return type == JSON_OBJECT ? *(reinterpret_cast<const JSONObject*>(data.objectValue)) : emptyJSONObject; }
    /// Return whether is an object that has the member.
    bool Contains(const std::string& key) const;

    static const JSONValue EMPTY;
    static const std::string emptyString;
    static const JSONArray emptyJSONArray;
    static const JSONObject emptyJSONObject;

private:
    bool Parse(const char*&pos, const char*& end);
    void SetType(JSONType newType);
    void CopyFrom(const JSONValue& rhs);

    static void WriteJSONString(std::string& dest, const std::string& str);
    static void WriteIndent(std::string& dest, int indent);
    static bool ReadJSONString(std::string& dest, const char*& pos, const char*& end, bool inQuote);
    static bool MatchString(const char* str, const char*& pos, const char*& end);
    static bool MatchChar(char c, const char*& pos, const char*& end);

    static bool NextChar(char& dest, const char*& pos, const char*& end, bool skipWhiteSpace)
    {
        while (pos < end)
        {
            dest = *pos;
            ++pos;
            if (!skipWhiteSpace || dest > 0x20)
                return true;
        }
        
        return false;
    }
    
    JSONType type;
    JSONData data;
};
