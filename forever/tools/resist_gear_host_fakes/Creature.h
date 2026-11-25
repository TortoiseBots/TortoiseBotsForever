// The one creature the release's boss facts read: whether it is alive, which entry it is (the boss table's key), its
// guid (what the map hands back) and where it stands (the release range's distance).
#pragma once

#include "Define.h"
#include "ObjectGuid.h"

class Creature
{
public:
    Creature(uint64 key, uint32 entry, float x = 0.0f, float y = 0.0f, float z = 0.0f)
        : _guid(ObjectGuid::Create<HighGuid::Creature>(key)), _entry(entry), _x(x), _y(y), _z(z) {}

    ObjectGuid const& GetGUID() const { return _guid; }
    uint32 GetEntry() const { return _entry; }
    bool IsAlive() const { return _alive; }

    void SetAlive(bool alive) { _alive = alive; }
    void SetPosition(float x, float y, float z)
    {
        _x = x;
        _y = y;
        _z = z;
    }
    float GetPositionX() const { return _x; }
    float GetPositionY() const { return _y; }
    float GetPositionZ() const { return _z; }

private:
    ObjectGuid _guid;
    uint32 _entry = 0;
    bool _alive = true;
    float _x = 0.0f;
    float _y = 0.0f;
    float _z = 0.0f;
};
