// FeetLog - one log line with everything that decides how the player's feet stand, before a preset and after Reset Player: with a bird race's
// preset between the two the feet did not come back right, and the line shows which part of it is different.

#include "Internal.h"

namespace RealMenu
{
    // Main / UI thread. a_preset: a_actor's look as RaceMenu saves it now (what each mod put on bones and body sliders); empty: saved here.
    void LogFeet(RE::Actor* a_actor, std::string_view a_when, std::string a_preset)
    {
        const auto base = a_actor ? a_actor->GetActorBase() : nullptr;
        const auto race = base ? a_actor->GetRace() : nullptr;
        const auto body = race && a_actor->Is3DLoaded() ? a_actor->Get3D(false) : nullptr;
        if (!body) {
            return;
        }
        const auto  sex = base->IsFemale() ? RE::SEXES::kFemale : RE::SEXES::kMale;
        const char* model = race->skeletonModels[sex].GetModel();
        const char* id = race->GetFormEditorID();
        std::string line = std::format("Feet: {} {} | {} {} | skeleton '{}', its race's '{}'", a_actor->GetDisplayFullName(), a_when, id ? id : "?",
            base->IsFemale() ? "female" : "male", body->name.c_str() ? body->name.c_str() : "", model ? model : "");
        if (const auto& biped = a_actor->GetBiped2(); biped) {
            const auto& feet = biped->objects[7];  // slot 37
            const char* mesh = feet.addon ? feet.addon->bipedModels[sex].GetModel() : nullptr;
            line += std::format(" | feet {:08X} '{}'", feet.addon ? feet.addon->GetFormID() : 0, mesh ? mesh : "");
        }
        for (const char* name : { "NPC", "CME L Thigh [LThg]", "CME L Calf [LClf]", "CME L Foot [Lft ]", "CME R Foot [Rft ]", "NPC L Foot [Lft ]" }) {
            if (const auto node = body->GetObjectByName(name)) {
                const auto& t = node->local;
                const auto& r = t.rotate.entry;
                line += std::format(" | {} at {:.2f},{:.2f},{:.2f} turn {:.2f},{:.2f},{:.2f} / {:.2f},{:.2f},{:.2f} x{:.2f}", name, t.translate.x, t.translate.y,
                    t.translate.z, r[0][0], r[0][1], r[0][2], r[1][0], r[1][1], r[1][2], t.scale);
            }
        }
        if (constexpr const char* kFile = "SRMNPC_Undo_Feet"; a_preset.empty() && SaveSwitchPreset(a_actor, kFile)) {
            const auto file = PresetJslot(kFile);
            {
                std::ifstream in(file, std::ios::binary);
                a_preset.assign(std::istreambuf_iterator<char>(in), {});
            }
            std::error_code ec;
            std::filesystem::remove(file, ec);
        }
        const auto look = nlohmann::ordered_json::parse(a_preset, nullptr, false);
        const auto list = [&](const char* a_key) { return look.is_object() && look.contains(a_key) && look[a_key].is_array() ? look[a_key] : nlohmann::ordered_json::array(); };
        const auto text = [](const nlohmann::ordered_json& a_entry, const char* a_key) {
            return a_entry.is_object() && a_entry.contains(a_key) && a_entry[a_key].is_string() ? a_entry[a_key].get<std::string>() : std::string();
        };
        const auto bones = list("transforms");
        line += std::format(" | {} bones with values:", bones.size());
        for (const auto& entry : bones) {
            const auto node = text(entry, "node");
            if ((node == "NPC" || node.contains("Foot") || node.contains("Toe") || node.contains("Calf") || node.contains("Root")) && entry.contains("keys")) {
                line += std::format(" {} {};", node, entry["keys"].dump());
            }
        }
        const auto sliders = list("bodyMorphs");
        line += std::format(" | {} body sliders:", sliders.size());
        for (const auto& entry : sliders) {
            const auto name = text(entry, "name");
            if (const auto low = Lower(name); (low.contains("heel") || low.contains("feet") || low.contains("foot") || low.contains("toe")) && entry.contains("keys")) {
                line += std::format(" {} {};", name, entry["keys"].dump());
            }
        }
        logger::info("{}", line);
    }
}
