--[[
    Cyclops Raid Leader
    -------------------
    A dedicated control panel for the Raid Leader module (mod-playerbot-raid-leader)
    on the WoW Progression repack. Same mechanism as CyclopsRaidControl: every button
    here just sends the real ".command" text via SendChatMessage(), which
    AzerothCore/TrinityCore intercepts and runs as a GM/module command before it is
    ever broadcast as chat -- nothing is said aloud, nothing here is a new capability,
    it's purely a typing shortcut.

    Every command wired up below was verified directly against this project's own
    live source before being hardcoded, not guessed from general WoW knowledge:
      - .raidleader on / off / go / spectate / spectatebot / status
        -> modules/mod-playerbot-raid-leader/src/cs_playerbot_raid_leader.cpp
           (ChatCommandTable "raidleader": on, off, go, spectate, spectatebot, status)
      - .groupsummon <name>
        -> src/server/scripts/Commands/cs_misc.cpp (top-level "groupsummon" command,
           HandleGroupSummonCommand) -- real AzerothCore core command, summons the
           named player's WHOLE GROUP to the caller. With no argument it defaults to
           your current target, or yourself if you have no target -- since this addon
           wants "always summon to me" behavior regardless of what's targeted, it
           always passes your own character name explicitly instead of relying on
           that default.
      - .tele <Name>
        -> data/sql/base/db_world/game_tele.sql (the real seeded game_tele rows).
           Every name in TELE_LOCATIONS below is copied verbatim from that file.
      - .go xyz <x> <y> <z> <mapId>
        -> src/server/scripts/Commands/cs_go.cpp (top-level "go" table, "xyz"
           subcommand, real core command). Used as a direct-coordinate fallback for
           Molten Core specifically -- this server's own `game_tele` row for
           "MoltenCore" has the wrong map id and actually lands you in Blackrock
           Depths, confirmed live by the user ("the molten core command sends us to
           brd hehe"). The coordinates below (1093.45, -469.41, -105.0, map 409) are
           the user's own field-verified in-game location for real Molten Core, not
           guessed -- map 409 also matches Molten Core's well-known real map id.

    Slash command: /crl or /raidleader (toggles the panel)
]]

local ADDON_NAME, ns = ...

-- Base path for the icon set dropped into this addon's Textures\ folder
-- (Raid Leader -- Cyclops Edition icon sheet). Built from ADDON_NAME so it
-- still resolves correctly if this folder is ever renamed.
local TEX = "Interface\\AddOns\\" .. ADDON_NAME .. "\\Textures\\"

-- ============================================================
-- Saved state
-- ============================================================

CyclopsRaidLeaderDB = CyclopsRaidLeaderDB or {}

local function GetSavedPanelPoint()
    local db = CyclopsRaidLeaderDB
    if db.panelPoint and db.panelRelPoint and db.panelX and db.panelY then
        return db.panelPoint, db.panelRelPoint, db.panelX, db.panelY
    end
    return "CENTER", "CENTER", 40, 0
end

local function SavePanelPoint(frame)
    local point, _, relPoint, x, y = frame:GetPoint()
    CyclopsRaidLeaderDB.panelPoint = point
    CyclopsRaidLeaderDB.panelRelPoint = relPoint
    CyclopsRaidLeaderDB.panelX = x
    CyclopsRaidLeaderDB.panelY = y
end

local function GetSavedIconPoint()
    local db = CyclopsRaidLeaderDB
    if db.iconPoint and db.iconRelPoint and db.iconX and db.iconY then
        return db.iconPoint, db.iconRelPoint, db.iconX, db.iconY
    end
    return "CENTER", "CENTER", -160, 0
end

local function SaveIconPoint(frame)
    local point, _, relPoint, x, y = frame:GetPoint()
    CyclopsRaidLeaderDB.iconPoint = point
    CyclopsRaidLeaderDB.iconRelPoint = relPoint
    CyclopsRaidLeaderDB.iconX = x
    CyclopsRaidLeaderDB.iconY = y
end

-- ============================================================
-- Dispatch helpers
-- ============================================================

local function RunCmd(cmd)
    if not cmd or cmd == "" then
        return
    end
    SendChatMessage("." .. cmd, "SAY")
    DEFAULT_CHAT_FRAME:AddMessage("|cff60c0ffCyclops Raid Leader:|r ran ." .. cmd)
end

-- ============================================================
-- Real raid teleport destinations (verbatim from game_tele.sql)
-- ============================================================

local TELE_LOCATIONS = {
    -- NOTE: this server's own ".tele MoltenCore" row has the wrong map id and lands
    -- in Blackrock Depths instead -- confirmed live by the user. Use a direct
    -- coordinate teleport instead of the (broken) named tele entry for this one.
    { label = "Molten Core",              key = "mc", raw = "go xyz 1093.45 -469.41 -105.0 409" },
    -- Temporary test teleport, field-verified at the BWL entrance on 2026-09-05.
    { label = "Blackwing Lair",           key = "bwl", raw = "go xyz -7673.03 -1106.08 396.651 469 0.6012512" },
    { label = "Onyxia's Lair",            key = "ony", tele = "OnyxiasLairInstance" },
    { label = "Zul'Gurub",                key = "zg", tele = "ZulGurub" },
    { label = "Ruins of Ahn'Qiraj",       key = "aq20", tele = "TheRuinsOfAhnQiraj" },
    { label = "Temple of Ahn'Qiraj",      key = "aq40", tele = "TheTempleOfAhnQiraj" },
    { label = "Karazhan",                 key = "kara", tele = "Karazhan" },
    { label = "Gruul's Lair",             key = "gruul", tele = "GruulsLair" },
    { label = "Magtheridon's Lair",       key = "mag", tele = "MagtheridonsLair" },
    { label = "Serpentshrine Cavern",     key = "ssc", tele = "SerpentshrineCavern" },
    { label = "Tempest Keep",             key = "tk", tele = "TempestKeep" },
    { label = "Zul'Aman",                 key = "za", tele = "ZulAman" },
    { label = "Hyjal Summit",             key = "hyjal", tele = "HyjalSummit" },
    { label = "Black Temple",             key = "bt", tele = "BlackTemple" },
    { label = "Sunwell Plateau",          key = "sunwell", tele = "SunwellPlateau" },
    { label = "Utgarde Keep",             tele = "UtgardeKeepInstance" },
    { label = "Utgarde Pinnacle",         tele = "UtgardePinnacleInstance" },
    { label = "The Violet Hold",          tele = "TheVioletHoldInstance" },
    { label = "Vault of Archavon",        key = "voa", tele = "VaultOfArchavonInstance" },
    { label = "Obsidian Sanctum",         key = "os", tele = "TheObsidianSanctumInstance" },
    { label = "Eye of Eternity",          key = "eoe", tele = "TheEyeOfEternityInstance" },
    { label = "Ulduar",                   key = "ulduar", tele = "UlduarInstance" },
    { label = "Trial of the Crusader",    key = "toc", tele = "TrialOfTheCrusaderInstance" },
    { label = "Icecrown Citadel",         key = "icc", tele = "IceCrownCitadelInstance" },
}

-- ============================================================
-- Launcher icon (small, always visible, movable, opens the panel)
-- ============================================================

local icon = CreateFrame("Button", "CyclopsRaidLeaderIcon", UIParent)
icon:SetSize(34, 34)
do
    local p, rp, x, y = GetSavedIconPoint()
    icon:SetPoint(p, UIParent, rp, x, y)
end
icon:SetMovable(true)
icon:EnableMouse(true)
icon:RegisterForDrag("LeftButton")
icon:SetScript("OnDragStart", icon.StartMoving)
icon:SetScript("OnDragStop", function(self)
    self:StopMovingOrSizing()
    SaveIconPoint(self)
end)

icon:SetBackdrop({
    bgFile = "Interface\\Buttons\\WHITE8X8",
    edgeFile = "Interface\\Tooltips\\UI-Tooltip-Border",
    edgeSize = 12,
    insets = { left = 2, right = 2, top = 2, bottom = 2 },
})
icon:SetBackdropColor(0.10, 0.10, 0.14, 0.95)
icon:SetBackdropBorderColor(0.83, 0.68, 0.21, 1) -- gold border to match the panel below

local iconTexture = icon:CreateTexture(nil, "ARTWORK")
iconTexture:SetPoint("TOPLEFT", icon, "TOPLEFT", 3, -3)
iconTexture:SetPoint("BOTTOMRIGHT", icon, "BOTTOMRIGHT", -3, 3)
iconTexture:SetTexture(TEX .. "Main")

-- Swaps the launcher icon between the "Active" (blue) and "Disabled" (orange)
-- Cyclops-edition art based on the last ON/OFF button YOU clicked in this
-- panel. NOTE: this addon never parses chat/server output, so this is only a
-- local memory of your last click here, not a live readout of the module's
-- real state -- click "Status" for ground truth.
local ICON_STATE_TEXTURE = {
    default = TEX .. "Main",
    on = TEX .. "Active",
    off = TEX .. "Disabled",
}
local function SetLauncherIconState(state)
    iconTexture:SetTexture(ICON_STATE_TEXTURE[state] or ICON_STATE_TEXTURE.default)
end

icon:SetScript("OnEnter", function(self)
    GameTooltip:SetOwner(self, "ANCHOR_BOTTOM")
    GameTooltip:AddLine("Cyclops Raid Leader")
    GameTooltip:AddLine("Click to open the panel. Drag to move.", 1, 1, 1)
    GameTooltip:Show()
end)
icon:SetScript("OnLeave", function() GameTooltip:Hide() end)

-- ============================================================
-- Main panel
-- ============================================================

local frame = CreateFrame("Frame", "CyclopsRaidLeaderFrame", UIParent)
frame:SetSize(300, 561)
do
    local p, rp, x, y = GetSavedPanelPoint()
    frame:SetPoint(p, UIParent, rp, x, y)
end
frame:SetMovable(true)
frame:EnableMouse(true)
frame:RegisterForDrag("LeftButton")
frame:SetScript("OnDragStart", frame.StartMoving)
frame:SetScript("OnDragStop", function(self)
    self:StopMovingOrSizing()
    SavePanelPoint(self)
end)
frame:SetBackdrop({
    bgFile = "Interface\\DialogFrame\\UI-DialogBox-Background",
    edgeFile = "Interface\\DialogFrame\\UI-DialogBox-Border",
    tile = true, tileSize = 32, edgeSize = 32,
    insets = { left = 11, right = 12, top = 12, bottom = 11 },
})
frame:Hide()

local function ToggleMainPanel()
    if frame:IsShown() then
        frame:Hide()
    else
        frame:Show()
    end
end
icon:SetScript("OnClick", ToggleMainPanel)

-- Title bar
local titleBar = CreateFrame("Frame", nil, frame)
titleBar:SetPoint("TOPLEFT", frame, "TOPLEFT", 12, -10)
titleBar:SetPoint("TOPRIGHT", frame, "TOPRIGHT", -12, -10)
titleBar:SetHeight(20)

local titleIcon = titleBar:CreateTexture(nil, "ARTWORK")
titleIcon:SetSize(18, 18)
titleIcon:SetPoint("LEFT", titleBar, "LEFT", 0, 0)
titleIcon:SetTexture(TEX .. "LeaderMT")

local title = titleBar:CreateFontString(nil, "OVERLAY", "GameFontNormal")
title:SetPoint("LEFT", titleIcon, "RIGHT", 4, 0)
title:SetText("Cyclops Raid Leader")

local closeBtn = CreateFrame("Button", nil, frame, "UIPanelCloseButton")
closeBtn:SetPoint("TOPRIGHT", frame, "TOPRIGHT", -4, -4)
closeBtn:SetScript("OnClick", function() frame:Hide() end)

-- Section helper: a small header font string
local function AddSectionHeader(anchorTo, anchorPoint, text, yOffset)
    local fs = frame:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
    fs:SetPoint("TOPLEFT", anchorTo, anchorPoint, 0, yOffset or -14)
    fs:SetText(text)
    fs:SetTextColor(0.83, 0.68, 0.21)
    return fs
end

-- Section helper: a full-width command button
local function AddCommandButton(anchorTo, anchorPoint, label, cmd, width, yOffset)
    local btn = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
    btn:SetSize(width or 260, 22)
    btn:SetPoint("TOPLEFT", anchorTo, anchorPoint, width and 0 or 0, yOffset or -6)
    btn:SetText(label)
    btn:SetScript("OnClick", function() RunCmd(cmd) end)
    return btn
end

-- ---- Core flow: ON / OFF / GO / STATUS ----
local coreHeader = AddSectionHeader(titleBar, "BOTTOMLEFT", "Core flow", -14)

local btnOn = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
btnOn:SetSize(125, 22)
btnOn:SetPoint("TOPLEFT", coreHeader, "BOTTOMLEFT", 0, -6)
btnOn:SetText("Raid Leader ON")
btnOn:SetScript("OnClick", function()
    RunCmd("raidleader on")
    SetLauncherIconState("on")
end)

local btnOff = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
btnOff:SetSize(125, 22)
btnOff:SetPoint("LEFT", btnOn, "RIGHT", 6, 0)
btnOff:SetText("Raid Leader OFF")
btnOff:SetScript("OnClick", function()
    RunCmd("raidleader off")
    SetLauncherIconState("off")
end)

local btnGo = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
btnGo:SetSize(125, 22)
btnGo:SetPoint("TOPLEFT", btnOn, "BOTTOMLEFT", 0, -6)
btnGo:SetText("GO")
btnGo:SetScript("OnClick", function() RunCmd("raidleader go") end)

local btnStatus = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
btnStatus:SetSize(125, 22)
btnStatus:SetPoint("LEFT", btnGo, "RIGHT", 6, 0)
btnStatus:SetText("Status")
btnStatus:SetScript("OnClick", function() RunCmd("raidleader status") end)

-- ---- Spectate ----
local spectateHeader = AddSectionHeader(btnGo, "BOTTOMLEFT", "Spectate", -14)

local btnSpectateToggle = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
btnSpectateToggle:SetSize(260, 22)
btnSpectateToggle:SetPoint("TOPLEFT", spectateHeader, "BOTTOMLEFT", 0, -6)
btnSpectateToggle:SetText("Toggle Spectate (immune/untargetable)")
btnSpectateToggle:SetScript("OnClick", function() RunCmd("raidleader spectate") end)

local spectateBotLabel = frame:CreateFontString(nil, "OVERLAY", "GameFontNormalSmall")
spectateBotLabel:SetPoint("TOPLEFT", btnSpectateToggle, "BOTTOMLEFT", 4, -10)
spectateBotLabel:SetText("Spectate through (own alt or raid member):")

local spectateBotEdit = CreateFrame("EditBox", "CyclopsRaidLeaderSpectateEdit", frame, "InputBoxTemplate")
spectateBotEdit:SetSize(180, 20)
spectateBotEdit:SetPoint("TOPLEFT", spectateBotLabel, "BOTTOMLEFT", 6, -8)
spectateBotEdit:SetAutoFocus(false)
spectateBotEdit:SetScript("OnEnterPressed", function(self)
    local name = self:GetText()
    if name and name ~= "" then
        RunCmd("raidleader spectatebot " .. name)
    end
    self:ClearFocus()
end)
spectateBotEdit:SetScript("OnEscapePressed", function(self) self:ClearFocus() end)

local btnSpectateBot = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
btnSpectateBot:SetSize(66, 22)
btnSpectateBot:SetPoint("LEFT", spectateBotEdit, "RIGHT", 8, 0)
btnSpectateBot:SetText("Go")
btnSpectateBot:SetScript("OnClick", function()
    local name = spectateBotEdit:GetText()
    if name and name ~= "" then
        RunCmd("raidleader spectatebot " .. name)
    end
    spectateBotEdit:ClearFocus()
end)

-- Keep the spectatebot box synced to your current target: picking a new target
-- automatically replaces whatever name was in there (no more manually deleting the
-- old one first), and clearing your target clears the box. Still fully editable by
-- hand afterward for an offline alt that can't be targeted directly.
local function UpdateSpectateBotEditFromTarget()
    local name = UnitName("target")
    spectateBotEdit:SetText(name or "")
end

-- ---- Group summon ----
local summonHeader = AddSectionHeader(spectateBotEdit, "BOTTOMLEFT", "Group", -14)

local btnSummon = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
btnSummon:SetSize(260, 22)
btnSummon:SetPoint("TOPLEFT", summonHeader, "BOTTOMLEFT", 0, -6)
btnSummon:SetText("Summon My Group To Me")
btnSummon:SetScript("OnClick", function()
    local myName = UnitName("player")
    if myName then
        RunCmd("groupsummon " .. myName)
    end
end)

-- ---- Guild Progression ----
local guildHeader = AddSectionHeader(btnSummon, "BOTTOMLEFT", "Guild Progression", -14)

local btnFillRoster = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
btnFillRoster:SetSize(125, 22)
btnFillRoster:SetPoint("TOPLEFT", guildHeader, "BOTTOMLEFT", 0, -6)
btnFillRoster:SetText("Fill Active Roster")
btnFillRoster:SetScript("OnClick", function() RunCmd("guildprog fill") end)

local btnOnlineRoster = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
btnOnlineRoster:SetSize(125, 22)
btnOnlineRoster:SetPoint("LEFT", btnFillRoster, "RIGHT", 6, 0)
btnOnlineRoster:SetText("Bring Roster Online")
btnOnlineRoster:SetScript("OnClick", function() RunCmd("guildprog online") end)

local btnFormParty = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
btnFormParty:SetSize(125, 22)
btnFormParty:SetPoint("TOPLEFT", btnFillRoster, "BOTTOMLEFT", 0, -6)
btnFormParty:SetText("Form 5-Player Party")
btnFormParty:SetScript("OnClick", function() RunCmd("guildprog group") end)

local btnFormRaid = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
btnFormRaid:SetSize(125, 22)
btnFormRaid:SetPoint("LEFT", btnFormParty, "RIGHT", 6, 0)
btnFormRaid:SetText("Form 40-Player Raid")
btnFormRaid:SetScript("OnClick", function() RunCmd("guildprog raid") end)

local btnGroupStatus = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
btnGroupStatus:SetSize(260, 22)
btnGroupStatus:SetPoint("TOPLEFT", btnFormParty, "BOTTOMLEFT", 0, -6)
btnGroupStatus:SetText("Group Preparation Status")
btnGroupStatus:SetScript("OnClick", function() RunCmd("guildprog groupstatus") end)

local btnDismissGroup = CreateFrame("Button", nil, frame, "UIPanelButtonTemplate")
btnDismissGroup:SetSize(260, 22)
btnDismissGroup:SetPoint("TOPLEFT", btnGroupStatus, "BOTTOMLEFT", 0, -6)
btnDismissGroup:SetText("Dismiss Guild Party / Raid")
btnDismissGroup:SetScript("OnClick", function()
    RunCmd("raidleader off")
    SetLauncherIconState("off")
    RunCmd("guildprog dismiss")
end)

-- ---- Teleport ----
local teleHeader = AddSectionHeader(btnDismissGroup, "BOTTOMLEFT", "Testing teleports", -14)

local teleDropDown = CreateFrame("Frame", "CyclopsRaidLeaderTeleDropDown", frame, "UIDropDownMenuTemplate")
teleDropDown:SetPoint("TOPLEFT", teleHeader, "BOTTOMLEFT", -16, -8)
UIDropDownMenu_SetWidth(teleDropDown, 220)
UIDropDownMenu_SetText(teleDropDown, "Select a raid...")

local function TeleDropDown_OnClick(self)
    UIDropDownMenu_SetText(teleDropDown, self.value.label)
    if self.value.raw then
        RunCmd(self.value.raw)
    else
        RunCmd("tele " .. self.value.tele)
    end
end

UIDropDownMenu_Initialize(teleDropDown, function(self, level)
    for _, loc in ipairs(TELE_LOCATIONS) do
        local info = UIDropDownMenu_CreateInfo()
        info.text = loc.label
        info.value = loc
        info.func = TeleDropDown_OnClick
        info.notCheckable = true
        UIDropDownMenu_AddButton(info)
    end
end)

-- ============================================================
-- Events
-- ============================================================

frame:RegisterEvent("PLAYER_TARGET_CHANGED")
frame:SetScript("OnEvent", function(self, event)
    if event == "PLAYER_TARGET_CHANGED" then
        UpdateSpectateBotEditFromTarget()
    end
end)

-- ============================================================
-- Slash command
-- ============================================================

SLASH_CYCLOPSRAIDLEADER1 = "/crl"
SLASH_CYCLOPSRAIDLEADER2 = "/raidleader"
SlashCmdList["CYCLOPSRAIDLEADER"] = ToggleMainPanel
