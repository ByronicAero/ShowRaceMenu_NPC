// TriReader - RaceMenu's Expressions sliders read a head part's own expression file (.tri), the one the game moves the face with when the
// NPC talks. RaceMenu looks for morphs named EXPR_<face> (women) / EXPR1_<face> (men) in files made for it, tied to the part's face
// slider file, and most NPC mods have none. Every slider step of RaceMenu goes through the game's own morph call, once per head part
// (MorphCall in MenuHooks.cpp): there the points of the part's face data (FOD) are moved as the expression file says, as RaceMenu does
// with its own files. Handing that file to the game's morph function instead moved nothing.
// A part that a RaceMenu add-on has files for (High Poly Head, COtR, UBE) is left to RaceMenu.

#include "Internal.h"

#include "TriMove.h"

namespace RealMenu
{
    namespace
    {
        using Covered = std::unordered_map<std::string, std::set<std::uint32_t>>;

        Covered           g_covered;         // face slider file (lower case) -> vertex counts add-ons have expression files for. Written once
        std::atomic<bool> g_reads{ false };  // g_covered is there, the reader is on

        // The head part whose face slider file a_tri is (the morph calls get a pointer into the part). Null: not one.
        RE::BGSHeadPart* PartOf(RE::TESModelTri* a_tri)
        {
            if (!a_tri) {
                return nullptr;
            }
            constexpr auto kSlot = offsetof(RE::BGSHeadPart, morphs) + sizeof(RE::TESModelTri) * RE::BGSHeadPart::MorphIndices::kChargenMorph;
            const auto     part = reinterpret_cast<RE::BGSHeadPart*>(reinterpret_cast<std::byte*>(a_tri) - kSlot);
            return part->formType == RE::FormType::HeadPart ? part : nullptr;
        }

        // Main thread: the meshes of the faces that hold a_shapes follow their moved points. A head still being built is not on its face
        // node yet: a few frames later again.
        void Show(const std::vector<RE::NiPointer<RE::BSGeometry>>& a_shapes, int a_tries)
        {
            std::set<RE::NiAVObject*>                  shown;
            std::vector<RE::NiPointer<RE::BSGeometry>> later;
            for (const auto& shape : a_shapes) {
                RE::NiAVObject* face = shape->parent;
                while (face && !(face->GetRTTI() && face->GetRTTI()->name && std::string_view(face->GetRTTI()->name).starts_with("BSFaceGenNiNode"))) {
                    face = face->parent;
                }
                if (!face) {
                    later.push_back(shape);
                } else if (shown.insert(face).second) {
                    FaceNodeUpdate(face);
                }
            }
            if (!later.empty() && a_tries > 0) {
                ShapeLater(32, [later = std::move(later), a_tries]() { Show(later, a_tries - 1); });
            }
        }

        // Any thread: the same at the next frame, once for all parts of a slider step.
        void ShowLater(RE::BSGeometry* a_shape)
        {
            static std::mutex                                 lock;
            static std::vector<RE::NiPointer<RE::BSGeometry>> waiting;
            std::lock_guard                                   guard(lock);
            if (std::ranges::none_of(waiting, [a_shape](const auto& a_w) { return a_w.get() == a_shape; })) {
                waiting.emplace_back(a_shape);
            }
            if (waiting.size() == 1) {
                SKSE::GetTaskInterface()->AddTask([]() {
                    std::vector<RE::NiPointer<RE::BSGeometry>> now;
                    {
                        std::lock_guard guard(lock);
                        now.swap(waiting);
                    }
                    Show(now, 10);
                });
            }
        }
    }

    std::shared_ptr<const TriFile> TriFileOf(const char* a_path)
    {
        static std::mutex                                                      lock;
        static std::unordered_map<std::string, std::shared_ptr<const TriFile>> files;
        const auto                                                             key = Lower(a_path);
        std::lock_guard                                                        guard(lock);
        const auto [it, fresh] = files.try_emplace(key);
        if (fresh) {
            if (auto tri = ReadTri(a_path)) {
                it->second = std::make_shared<const TriFile>(std::move(*tri));
            }
        }
        return it->second;
    }

    bool MoveFace(RE::BSGeometry* a_shape, const std::vector<float>& a_steps, float a_weight)
    {
        const auto fod = a_shape ? reinterpret_cast<std::byte*>(a_shape->GetExtraData("FOD")) : nullptr;
        const auto count = fod ? *reinterpret_cast<std::uint32_t*>(fod + 0x24) : 0u;
        const auto verts = fod ? *reinterpret_cast<float**>(fod + 0x18) : nullptr;
        if (!verts || static_cast<std::size_t>(count) * 3 != a_steps.size()) {
            return false;
        }
        for (std::size_t i = 0; i < a_steps.size(); ++i) {
            verts[i] += a_steps[i] * a_weight;
        }
        ShowLater(a_shape);
        return true;
    }

    void StartTriReader(const std::unordered_map<std::string, std::set<std::uint32_t>>& a_covered)
    {
        g_covered = a_covered;
        g_reads = true;
    }

    std::optional<bool> OwnExpression(const RE::BSFixedString* a_name, RE::TESModelTri* a_tri, void** a_shape, float a_weight)
    {
        const char* name = a_name && a_name->c_str() ? a_name->c_str() : "";
        if (!g_reads.load() || _strnicmp(name, "EXPR", 4) != 0) {
            return std::nullopt;
        }
        const char* face = _strnicmp(name, "EXPR_", 5) == 0 ? name + 5 : _strnicmp(name, "EXPR1_", 6) == 0 ? name + 6 : nullptr;
        const auto  geo = a_shape ? static_cast<RE::BSGeometry*>(*a_shape) : nullptr;
        const auto  part = face && *face && geo ? PartOf(a_tri) : nullptr;
        const char* chargen = part ? a_tri->GetModel() : nullptr;
        const char* file = part ? part->morphs[RE::BGSHeadPart::MorphIndices::kDefaultMorph].GetModel() : nullptr;
        if (!chargen || !file || !*file) {
            return std::nullopt;
        }
        const auto     fod = reinterpret_cast<std::byte*>(geo->GetExtraData("FOD"));
        const auto     count = fod ? *reinterpret_cast<std::uint32_t*>(fod + 0x24) : 0u;
        RE::NiPoint3*  verts = fod ? *reinterpret_cast<RE::NiPoint3**>(fod + 0x18) : nullptr;
        if (!verts || !count) {
            return std::nullopt;
        }
        if (const auto it = g_covered.find(Lower(chargen)); it != g_covered.end() && it->second.contains(count)) {
            return std::nullopt;
        }
        const auto tri = TriFileOf(file);
        const bool fits = tri && tri->head[0] == count;
        float      most = 0.0f;
        bool       found = false;
        if (fits) {
            const auto morph = std::ranges::find_if(tri->morphs, [face](const TriMorph& a_m) { return _stricmp(a_m.name.c_str(), face) == 0; });
            if (found = morph != tri->morphs.end(); found) {
                most = TriMove::Add({ reinterpret_cast<float*>(verts), static_cast<std::size_t>(count) * 3 }, morph->data, morph->mult * a_weight);
                ShowLater(geo);
            }
        }
        static std::mutex                           lock;
        static std::unordered_set<RE::BGSHeadPart*> logged;
        {
            std::lock_guard guard(lock);
            if (logged.size() < 60 && logged.insert(part).second) {
                logger::info("TriReader: {} [{:08X}] - its own '{}' moves it with Expressions ({} of {} points; {} {:.2f}: {})",
                    part->GetFormEditorID() ? part->GetFormEditorID() : "?", part->GetFormID(), file, tri ? tri->head[0] : 0, count, face, a_weight,
                    !tri ? "file not readable" : !fits ? "made for another mesh, left out" : found ? std::format("up to {:.2f} units", most) : "not in the file");
            }
        }
        return found;
    }
}
