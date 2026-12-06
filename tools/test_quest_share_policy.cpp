// Which bots carry the quest-share answer, and what each one answers. The core keeps a share pending on the bot until
// the bot answers and refuses every later share to it as busy, so the kit decides whether a bot can ever be shared with
// again. The answer itself is AcceptQuestShareAction (AcceptQuestAction.cpp): a hire's policy refusal still clears the
// offer (tbhost::quest::AcceptShareDirect clears it before the policy check).
#include "../ai/playerbot/policy/quest/QuestSharePolicy.h"
#include "../runtime/policy/hire/HireQuestPolicy.h"

#include <cstdlib>
#include <iostream>

#define CHECK(x) do { \
    if (!(x)) { \
        std::cerr << "Assertion failed at line " << __LINE__ << ": " #x "\n"; \
        std::exit(1); \
    } \
} while (0)

using ai::KitAnswersQuestShares;
using TortoiseBots::HireMayDoQuests;

namespace
{
    enum class Answer { None, Take, Decline };

    // A pending share on a bot of each kind: no answer row means the offer stays pending (the bug); with the row an
    // allowed bot takes the quest and a hire declines, and both answers clear the offer.
    Answer AnswerOf(bool isFreeBot, bool hasRealPlayerMaster, bool isHired)
    {
        if (!KitAnswersQuestShares(isFreeBot, hasRealPlayerMaster))
            return Answer::None;
        return HireMayDoQuests(isHired) ? Answer::Take : Answer::Decline;
    }
}

int main()
{
    // An owned alt (not a pool bot) following its player: takes the share.
    CHECK(KitAnswersQuestShares(false, true));
    CHECK(AnswerOf(false, true, false) == Answer::Take);
    // An owned alt whose master is not live at the kit build (logged in alone, or the player is gone) still answers.
    CHECK(KitAnswersQuestShares(false, false));
    // A hire: carries the row and declines, so the offer clears.
    CHECK(KitAnswersQuestShares(false, true));
    CHECK(AnswerOf(false, true, true) == Answer::Decline);
    // A pool bot in a real player's party (it has a real player master): answers like an alt.
    CHECK(KitAnswersQuestShares(true, true));
    CHECK(AnswerOf(true, true, false) == Answer::Take);
    // A free pool bot with no real player master keeps its world kit: no answer row, as before.
    CHECK(!KitAnswersQuestShares(true, false));
    CHECK(AnswerOf(true, false, false) == Answer::None);

    std::cout << "All quest share answer kit tests passed.\n";
    return 0;
}
