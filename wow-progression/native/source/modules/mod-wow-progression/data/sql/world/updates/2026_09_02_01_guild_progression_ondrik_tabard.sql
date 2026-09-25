-- Guild Progression -- Ondrik as guild tabard designer (v0.4.11)
--
-- User request: "if we can can we get the guild form npc to be able to create guild tabard
-- that would be great also so its not hidden away in the city but apart of our guild
-- progression npc"
--
-- Grants Marshal Ondrik Cyclops (990110 Alliance, 990111 Horde) UNIT_NPC_FLAG_TABARDDESIGNER,
-- the real AzerothCore npcflag that lets the client send CMSG_TABARDVENDOR_ACTIVATE at him and
-- lets npc_guild_progression_ondrik.cpp's new "Design our guild tabard" gossip option call the
-- real WorldSession::SendTabardVendorActivate(guid) (NPCHandler.cpp, confirmed real and public)
-- directly. No other server-side work is needed once the client opens that window -- the actual
-- emblem save round-trips through the CMSG_SAVE_GUILD_EMBLEM opcode straight to Guild::HandleSetEmblem
-- (Guild.cpp), which already exists and already works; this migration + the matching gossip option
-- are the entire feature.
--
-- Flag value CONFIRMED: the numeric value below (524288 / 0x80000) was initially sourced from a
-- comment in this repo's own GossipDef.h line 46 ("GOSSIP_OPTION_TABARDDESIGNER = 11,
-- //UNIT_NPC_FLAG_TABARDDESIGNER (524288)"), then cross-checked directly against the real
-- UnitDefines.h enum declaration once the device bridge reconnected this session:
--   UNIT_NPC_FLAG_TABARDDESIGNER = 0x00080000, // TITLE is guild tabard designer DESCRIPTION 100%
--   (src/server/game/Entities/Unit/UnitDefines.h, line 341)
-- 0x00080000 == 524288 exactly -- confirmed correct, not a guess.
--
-- Idempotent: only sets the bit if it isn't already set, same pattern as the v0.4.10 quest-giver
-- npcflag OR-in (2026_09_02_00_guild_progression_ondrik_quests.sql) -- safe to re-run.

UPDATE creature_template
SET npcflag = npcflag | 524288
WHERE entry IN (990110, 990111)
  AND (npcflag & 524288) = 0;
