// Pruning of dead loot-view entries across forever-bots pins.
//
// ForeverCore 0.1.40 adds Player::PruneDeadLootViews and asks every walker of GetAELootView to call it first: the view
// can still hold an entry whose Loot was freed. The 0.1.39.1 headers have no such member, so the call is compiled only
// when the player type provides it and one source tree builds against both pins.
#pragma once

#include <type_traits>
#include <utility>

namespace tbhost
{
namespace lootview
{
namespace detail
{
template <class T, class = void>
struct HasPruneDeadLootViews : std::false_type
{
};

template <class T>
struct HasPruneDeadLootViews<T, std::void_t<decltype(std::declval<T*>()->PruneDeadLootViews())>> : std::true_type
{
};
} // namespace detail

// The parameter is a template so the member call stays dependent: inside a non-template function a discarded
// `if constexpr` branch is still checked, and the 0.1.39.1 headers would reject it.
template <class T>
inline void PruneDeadViews(T* bot)
{
    if (!bot)
        return;
    if constexpr (detail::HasPruneDeadLootViews<T>::value)
        bot->PruneDeadLootViews();
}
} // namespace lootview
} // namespace tbhost
