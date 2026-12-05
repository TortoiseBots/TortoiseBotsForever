#pragma once

// The layer's banner click is not exercised by the walk test: no step in it names a click target.
class Player;
class GameObject;

namespace tbhost
{
inline bool UseGameObject(Player*, GameObject*) { return false; }
}
