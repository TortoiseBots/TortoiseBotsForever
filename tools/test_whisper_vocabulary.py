#!/usr/bin/env python3
"""The whispered-word table test (TBF #551).

Every word of TortoiseBots' chat vocabulary (`ChatTriggerContext.h`) must have exactly one fate:

  * answered by the bot engine: its trigger and every action the chat strategy fires for it are registered in
    `forever/src/slice/SliceAiObjectContext.cpp`, and the whisper page documents it;
  * answered by the host before the engine sees the line (the guild driver and the mage teleport word), with the
    handler named in the table and the file still holding it;
  * owned by a feature ticket of its own, so this round may leave it unregistered. The table names the owner and the
    test proves the word has not been half-registered (no trigger in the slice).

A word outside all three fails. The frozen `TB_WORDS` list pins the Turtle vocabulary at the 142 triggers of the
baseline, so a word silently dropped from the module's trigger header is caught too.

Run: python3 -m unittest tools/test_whisper_vocabulary.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
TRIGGER_CONTEXT = ROOT / 'ai' / 'playerbot' / 'strategy' / 'triggers' / 'ChatTriggerContext.h'
CHAT_STRATEGY = ROOT / 'ai' / 'playerbot' / 'strategy' / 'generic' / 'ChatCommandHandlerStrategy.cpp'
SLICE_CONTEXT = ROOT / 'forever' / 'src' / 'slice' / 'SliceAiObjectContext.cpp'
WHISPER_DOC = ROOT / 'docs' / 'play' / 'commands' / 'whispers.md'

# The Turtle baseline vocabulary (TortoiseBots ChatTriggerContext.h, 906b71933): 142 words.
TB_WORDS = [
    'quests', 'quest reward', 'stats', 'leave', 'rep', 'reputation', 'log', 'los', 'drop', 'roll', 'share', 'q',
    'll', 'ss', 'loot', 'add all loot', 'release', 'corpse run', 'teleport', 'taxi', 'repair', 'u', 'use', 'c',
    'items', 'inventory', 'inv', 'e', 'equip', 'keep', 'ue', 's', 'b', 'bb', 'r', 't', 'nt', 'talents', 'spells',
    'co', 'nc', 'de', 'react', 'all', 'trainer', 'attack', 'attack rti', 'pull', 'pullback', 'pull back',
    'pull rti', 'end pull', 'chat', 'accept', 'home', 'load ai', 'list ai', 'save ai', 'reset ai', 'reset strats',
    'reset values', 'destroy', 'emote', 'buff', 'help', 'gb', 'gbank', 'bank', 'follow', 'wander', 'stay',
    'guard', 'free', 'wait for attack time', 'pet', 'focus heal', 'follow target', 'boost target', 'buff target',
    'revive target', 'self res', 'flee', 'grind', 'tank attack', 'talk', 'portal', 'cast', 'castnc', 'invite',
    'join', 'lfg', 'spell', 'rti', 'revive', 'runaway', 'warning', 'position', 'summon', 'who', 'where',
    'save mana', 'max dps', 'possible attack targets', 'attackers', 'formation', 'stance', 'sendmail', 'mail',
    'outfit', 'go', 'ready', 'rebuff', 'debug', 'cdebug', 'cs', 'wts', 'hire', 'craft', 'flag', 'range', 'ra',
    'give leader', 'unlock traded item', 'cheat', 'ah', 'ah bid', 'ah cancel', 'guild invite', 'guild join',
    'guild promote', 'guild demote', 'guild remove', 'guild leave', 'guild leader', 'bg free', 'move style',
    'jump', 'doquest', 'skill', 'faction', 'set value', 'speak',
]

# Words the host answers itself, before the engine's command list. The value is (file, symbol) evidence.
HOST_ANSWERED = {
    'teleport': ('forever/src/host/TbEngineBrain.cpp', 'HandleMageTeleportWhisper'),
    'guild invite': ('forever/src/host/TbHostGuildJoin.cpp', 'HandleWhisper'),
    'guild join': ('forever/src/host/TbHostGuildJoin.cpp', 'HandleWhisper'),
    'guild promote': ('forever/src/host/TbHostGuildJoin.cpp', 'HandleWhisper'),
    'guild demote': ('forever/src/host/TbHostGuildJoin.cpp', 'HandleWhisper'),
    'guild remove': ('forever/src/host/TbHostGuildJoin.cpp', 'HandleWhisper'),
    'guild leave': ('forever/src/host/TbHostGuildJoin.cpp', 'HandleWhisper'),
    'guild leader': ('forever/src/host/TbHostGuildJoin.cpp', 'HandleWhisper'),
}

# Words a larger feature owns; this round must leave them unregistered so the owning ticket wires them whole.
FEATURE_WORDS = {
    'bank': 'bank/gbank whisper words (#617)',
    'gb': 'bank/gbank whisper words (#617)',
    'gbank': 'bank/gbank whisper words (#617)',
    'sendmail': 'mail whisper words',
    'craft': 'craft/wts whisper words',
    'wts': 'craft/wts whisper words',
    'unlock traded item': 'traded-item unlock',
    'castnc': 'cast/portal words',
    'portal': 'cast/portal words',
    'summon': 'summoning (#586)',
    'hire': 'hiring words',
    'lfg': 'dungeon finder (#550)',
    'bg free': 'battleground words',
    'flag': 'battleground words',
    'wander': 'the wander feature',
    'cheat': 'cheat words',
    'ready': 'ready check (#355)',
    'rebuff': 'ready check (#355)',
}


# Turtle words the module answers under a long alias: `r` is `reward` in the trigger header.
TRIGGER_ALIASES = {
    'r': 'reward',
}


def read(path):
    return path.read_text(encoding='utf-8')


def context_block(text, class_name):
    start = text.index('class ' + class_name)
    brace = text.index('{', start)
    depth = 0
    for i in range(brace, len(text)):
        if text[i] == '{':
            depth += 1
        elif text[i] == '}':
            depth -= 1
            if depth == 0:
                return text[brace:i + 1]
    raise AssertionError('unbalanced context class ' + class_name)


def context_keys(text, class_name):
    return set(re.findall(r'creators\["([^"]+)"\]', context_block(text, class_name)))


def trigger_registry():
    """key -> the trigger name ChatCommandTrigger is built with (they differ for aliases like `loot`)."""
    text = read(TRIGGER_CONTEXT)
    return dict(re.findall(
        r'creators\["([^"]+)"\]\s*=\s*\[\]\(PlayerbotAI\* ai\)\s*\{\s*return new ChatCommandTrigger\(ai, "([^"]+)"\)',
        text))


def strategy_mapping():
    text = read(CHAT_STRATEGY)
    supported = set(re.findall(r'supported\.push_back\("([^"]+)"\);', text))
    special = {}
    for word, body in re.findall(
            r'triggers\.push_back\(new TriggerNode\(\s*"([^"]+)",\s*NextAction::array\(0,([^;]*?)\)\);', text, re.S):
        special[word] = re.findall(r'new NextAction\("([^"]+)"', body)
    return supported, special


def actions_for(word, trigger_name, supported, special):
    if word in special:
        return special[word]
    if trigger_name in supported:
        return [trigger_name]
    if word in supported:
        return [word]
    return []


def not_ported_words():
    text = read(WHISPER_DOC)
    start = text.index('## Not on ForeverCore yet')
    end = text.find('\n## ', start + 1)
    section = text[start:end if end != -1 else len(text)]
    return set(re.findall(r'`([^`]+)`', section))


class WhisperVocabulary(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.triggers = trigger_registry()
        cls.slice = read(SLICE_CONTEXT)
        cls.slice_triggers = set()
        for name in ('SliceTriggerContext', 'SliceChatTriggerContext', 'SliceWorldPacketTriggerContext'):
            cls.slice_triggers |= context_keys(cls.slice, name)
        cls.slice_actions = set()
        for name in ('SliceActionContext', 'SliceChatActionContext', 'SliceWorldPacketActionContext'):
            cls.slice_actions |= context_keys(cls.slice, name)
        cls.supported, cls.special = strategy_mapping()

    def test_baseline_vocabulary_is_pinned(self):
        self.assertEqual(142, len(TB_WORDS))
        self.assertEqual(set(TB_WORDS), set(self.triggers) - set(TRIGGER_ALIASES.values()),
                         'the module trigger header no longer matches TB')
        for alias, name in sorted(TRIGGER_ALIASES.items()):
            self.assertIn(name, self.triggers, 'alias %s has no trigger %s' % (alias, name))

    def test_every_word_has_one_fate(self):
        overlap = set(HOST_ANSWERED) & set(FEATURE_WORDS)
        self.assertFalse(overlap, 'word claimed twice: %s' % sorted(overlap))
        engine_words = set(TB_WORDS) - set(HOST_ANSWERED) - set(FEATURE_WORDS)

        unanswered = []
        for word in sorted(engine_words):
            trigger_name = TRIGGER_ALIASES.get(word, word)
            if trigger_name not in self.slice_triggers:
                unanswered.append(word + ' (trigger)')
                continue
            actions = actions_for(word, self.triggers[trigger_name], self.supported, self.special)
            if not actions:
                unanswered.append(word + ' (no strategy row)')
                continue
            for action in actions:
                if action not in self.slice_actions:
                    unanswered.append(word + ' (action %s)' % action)
        self.assertFalse(unanswered, 'whisper words neither answered nor owned:\n  %s' % '\n  '.join(unanswered))

    def test_feature_words_stay_unregistered(self):
        half = sorted(word for word in FEATURE_WORDS if word in self.slice_triggers)
        self.assertFalse(half, 'feature words registered without their feature: %s' % half)

    def test_host_words_have_their_handler(self):
        for word, (path, symbol) in sorted(HOST_ANSWERED.items()):
            text = read(ROOT / path)
            self.assertIn(symbol, text, '%s is claimed to answer `%s` but %s no longer holds %s' %
                          (path, word, path, symbol))

    def test_whisper_page_documents_the_vocabulary(self):
        doc = read(WHISPER_DOC)
        missing = [word for word in TB_WORDS
                   if word not in HOST_ANSWERED and word not in FEATURE_WORDS and '`%s`' % word not in doc]
        self.assertFalse(missing, 'answered words missing from the whisper page: %s' % missing)

    def test_not_ported_section_is_the_feature_list(self):
        stale = sorted(not_ported_words() & (set(TB_WORDS) - set(FEATURE_WORDS)))
        self.assertFalse(stale, 'the whisper page still lists answered words as not ported: %s' % stale)
        missing = sorted(word for word in FEATURE_WORDS if '`%s`' % word not in read(WHISPER_DOC))
        self.assertFalse(missing, 'feature words missing from the not-ported section: %s' % missing)


if __name__ == '__main__':
    unittest.main()
