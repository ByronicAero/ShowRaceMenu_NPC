#pragma once

// PluginLooks - 0.5.102 (user: Actors column "NPC Addon" = only the plugin that really changed an NPC's look, not any
// plugin overriding its record): the plugin files themselves are read (NPC_ records, look fields only) and each
// override's look is compared with the one before it in the load order.

namespace PluginLooks
{
    // kDataLoaded (any thread): reads, in a background thread, every plugin that overrides an NPC record and keeps the
    // result per NPC. LookAddonOf answers "" until it is done (a few seconds after the main menu shows).
    void Start();

    // Any thread: the LAST plugin whose override changed a_npc's look (race, head parts, hair colour, face texture,
    // skin, height / weight, skin tone, face sliders / parts, tint layers, template) compared with the plugin before
    // it; "" = none, not read yet, or an NPC made while playing.
    std::string LookAddonOf(const RE::TESNPC* a_npc);

    // Any thread: a_npc is a race's first preset and its plugin gives it no face sliders / shapes (UBE's presets): what the game
    // has in memory for it is not a face to use. False also until the plugins are read.
    bool PresetWithoutFace(const RE::TESNPC* a_npc);
}
