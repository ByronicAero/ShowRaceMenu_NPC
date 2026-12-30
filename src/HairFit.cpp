// HairFit - see HairFit.h. How the points move: include\HairShell.h. The idea came from Dynamic Helmet Hair by hasaryo; the way a hair is copied for
// one actor is the one of Hair Positioner by qtuna.
//  - Who moves a hair, in this order: this fit first, Hair Positioner's sliders on top of it, Dynamic Helmet Hair last (under a helmet). Both read
//    a hair as it is when they start, so a new hair is fitted at once and, once done, what they make of it is left alone. When one of them was
//    faster the hair's own points come from its file, not from the moved ones.
//  - The game shares a mesh's points between everybody who wears it: a hair of its own is copied for the actor first.
//  - A mod's own hair for its head stays as it is, and so does all hair on heads of normal size. A mod race's hair (Erin's) on another head is
//    measured from that race's head.

#include "HairFit.h"

#include "HairPos.h"
#include "HairShell.h"
#include "Hotkey.h"
#include "RaceList.h"
#include "RealMenu/Internal.h"
#include "Upkeep.h"

#include <d3d11.h>

namespace HairFit
{
    namespace
    {
        using M = RE::BGSHeadPart::MorphIndices;
        using T = RE::BGSHeadPart::HeadPartType;
        using Places = std::vector<RE::NiPoint3>;

        // A hair mesh fitted here.
        struct Done
        {
            RE::NiPointer<RE::BSGeometry>      geo;
            RE::NiPointer<RE::NiSkinPartition> own, fitted;  // not a dynamic mesh: the shared points and the actor's
            Places                             steps;        // a dynamic mesh: how far each point went
            RE::NiPoint3                       first;        // ... and where the first of them (kProbe) was before
            std::size_t                        probe = 0;    // the point that went farthest
            const HairShell::Fit*              fit = nullptr;
        };
        std::unordered_map<RE::BSGeometry*, Done> g_done;
        std::unordered_set<RE::BSGeometry*>       g_left;  // meshes that can't be fitted; compared only
        std::atomic<bool>                         g_menu{ false };
        std::mutex                                g_working;          // all of the above; never waited for

        // Another mod can have moved a_actor's new hair already. a_dynamic: Dynamic Helmet Hair (under headgear) leaves the points of other
        // meshes as they were.
        bool MovedAlready(RE::Actor* a_actor, bool a_dynamic)
        {
            static const bool helmets = GetModuleHandleW(L"DynamicHelmetHair.dll") != nullptr;
            using Slot = RE::BGSBipedObjectForm::BipedObjectSlot;
            if (helmets && a_dynamic && (a_actor->GetWornArmor(Slot::kHead) || a_actor->GetWornArmor(Slot::kHair) || a_actor->GetWornArmor(Slot::kCirclet))) {
                return true;
            }
            return HairPos::CanHaveMoved(a_actor);
        }

        RE::NiPoint3 ToBone(const RE::NiTransform& a_bind, const RE::NiPoint3& a_p) { return a_bind.rotate * (a_p * a_bind.scale) + a_bind.translate; }

        // Where a_geo's points are from the head's bone. False: it does not hang on that bone (RealMenu::HeadBind takes any other one then).
        bool OnHead(RE::BSGeometry* a_geo, RE::NiTransform& a_out)
        {
            const auto skin = a_geo->GetGeometryRuntimeData().skinInstance.get();
            const auto data = skin ? skin->skinData.get() : nullptr;
            for (std::uint32_t i = 0; data && data->boneData && skin->bones && i < data->bones; ++i) {
                if (const auto bone = skin->bones[i]; bone && bone->name.c_str() && std::strstr(bone->name.c_str(), "NPC Head [Head]")) {
                    a_out = data->boneData[i].skinToBone;
                    return true;
                }
            }
            return false;
        }

        // The skull of the head a_face, in the head bone's space. a_bind null: Skyrim's own heads (head bone space, or standing on the ground).
        std::optional<HairShell::Skull> SkullOf(RE::BGSHeadPart* a_face, const RE::NiTransform* a_bind)
        {
            const char* path = a_face ? a_face->morphs[M::kDefaultMorph].GetModel() : nullptr;
            const auto  tri = path && *path ? RealMenu::TriFileOf(path) : nullptr;
            if (!tri) {
                return std::nullopt;
            }
            auto head = RealMenu::HeadFrom(*tri);
            if (a_bind) {
                for (auto& p : head.points) {
                    const auto q = ToBone(*a_bind, { p[0], p[1], p[2] });
                    p = { q.x, q.y, q.z };
                }
            } else if (std::ranges::any_of(head.points, [](const auto& a_p) { return a_p[2] > 60.0f; })) {
                for (auto& p : head.points) {
                    p[1] += 1.5475f;
                    p[2] -= 120.3436f;
                }
            }
            const auto left = BorrowFace::MiddleOf(head, "BlinkLeft"), right = BorrowFace::MiddleOf(head, "BlinkRight");
            const float eyes = left && right ? ((*left)[2] + (*right)[2]) * 0.5f : FLT_MAX;
            return std::abs(eyes) < 20.0f ? HairShell::SkullOf(head.points, RealMenu::TrianglesOf(*tri), eyes) : std::nullopt;
        }

        // Who a hair was made for: a race whose head it fits. Only for races of mods: the first one of them with a head (Erin). 0: none.
        RE::FormID MadeFor(RE::BGSHeadPart* a_hair)
        {
            const auto list = a_hair->validRaces;
            if (!list) {
                return 0x13746;
            }
            const auto has = [list](RE::FormID a_race) {
                const auto race = RE::TESForm::LookupByID(a_race);
                return race && list->HasForm(race);
            };
            for (const RE::FormID race : { 0x13746u, 0x13741u, 0x13742u, 0x13743u, 0x13744u, 0x13747u, 0x13748u, 0x13749u }) {
                if (has(race)) {
                    return 0x13746;  // men, elves and orcs have one head shape
                }
            }
            if (has(0x13745) || has(0x13740)) {
                return has(0x13745) ? 0x13745 : 0x13740;
            }
            RE::FormID found = 0;
            list->ForEachForm([&](RE::TESForm& a_form) {
                const auto race = a_form.As<RE::TESRace>();
                if (race && (RealMenu::FaceOfRace(race, true) || RealMenu::FaceOfRace(race, false))) {
                    found = race->GetFormID();
                    return RE::BSContainer::ForEachResult::kStop;
                }
                return RE::BSContainer::ForEachResult::kContinue;
            });
            return found;
        }

        // How a_hair goes on a_face (its mesh a_geo). Null: as it is.
        const HairShell::Fit* FitFor(RE::BGSHeadPart* a_hair, RE::BGSHeadPart* a_face, RE::BSGeometry* a_geo, bool a_female, RE::TESRace* a_race)
        {
            const auto made = MadeFor(a_hair);
            const auto maker = RE::TESForm::LookupByID<RE::TESRace>(made);
            if (!maker || a_hair->GetFile(0) == a_face->GetFile(0) || (RaceList::Custom(maker) && a_race && a_hair->validRaces->HasForm(a_race))) {
                return nullptr;
            }
            using Flag = RE::BGSHeadPart::Flag;
            const bool women = a_hair->flags.all(Flag::kFemale), men = a_hair->flags.all(Flag::kMale);
            const bool female = women != men ? women : a_female;
            static std::map<std::tuple<RE::BGSHeadPart*, RE::FormID, bool>, std::optional<HairShell::Fit>> fits;
            const auto [it, fresh] = fits.try_emplace({ a_face, made, female });
            if (fresh) {
                RE::NiTransform bind;
                const auto      from = SkullOf(RealMenu::FaceOfRace(maker, female), nullptr);
                const auto      to = OnHead(a_geo, bind) ? SkullOf(a_face, &bind) : std::nullopt;
                const char*     id = a_face->GetFormEditorID();
                if (from && to) {
                    auto       fit = HairShell::Between(*from, *to);
                    const bool other = fit.apart >= HairShell::kOtherSize && fit.apart < 15.0f;
                    logger::info("HairFit: {} [{:08X}] - its scalp is {:.2f} units from the {} head of {}: {}", id ? id : "?", a_face->GetFormID(), fit.apart,
                        female ? "women's" : "men's", maker->GetFormEditorID() ? maker->GetFormEditorID() : "?", other ? "hair is fitted to it" : "hair stays as it is");
                    if (other) {
                        it->second = std::move(fit);
                    }
                } else {
                    logger::info("HairFit: {} [{:08X}] - its shape can't be measured ({}): hair stays as it is", id ? id : "?", a_face->GetFormID(),
                        from ? "its own head" : "the head the hair is made for");
                }
            }
            return it->second ? &*it->second : nullptr;
        }

        std::uint32_t Stride(const RE::BSGraphics::VertexDesc& a_desc)
        {
            std::uint64_t raw = 0;
            std::memcpy(&raw, &a_desc, sizeof(raw));
            return static_cast<std::uint32_t>(raw & 0xF) * 4;
        }

        // The points of a mesh that never changes shape. Empty: they can't be read.
        Places PartitionPoints(const RE::NiSkinPartition* a_part)
        {
            Places     out;
            const auto buff = a_part && a_part->numPartitions > 0 ? a_part->partitions[0].buffData : nullptr;
            const auto stride = buff ? Stride(a_part->partitions[0].vertexDesc) : 0u;
            if (!buff || !buff->rawVertexData || stride < 16 || !a_part->partitions[0].vertexDesc.HasFlag(RE::BSGraphics::Vertex::VF_VERTEX)) {
                return out;
            }
            out.resize(a_part->vertexCount);
            for (std::size_t i = 0; i < out.size(); ++i) {
                std::memcpy(&out[i], buff->rawVertexData + i * stride, 12);
            }
            return out;
        }

        // A mesh whose points are in a block of their own (x, y, z, w each). Null: not such a one.
        RE::BSDynamicTriShape* Dynamic(RE::BSGeometry* a_geo)
        {
            const auto dyn = a_geo->AsDynamicTriShape();
            return dyn && dyn->GetDynamicTrishapeRuntimeData().dynamicData && dyn->GetTrishapeRuntimeData().vertexCount > 0 ? dyn : nullptr;
        }

        Places DynamicPoints(RE::BSDynamicTriShape* a_dyn)
        {
            auto&               data = a_dyn->GetDynamicTrishapeRuntimeData();
            Places              out(a_dyn->GetTrishapeRuntimeData().vertexCount);
            RE::BSSpinLockGuard lock(data.lock);
            for (std::size_t i = 0; i < out.size(); ++i) {
                std::memcpy(&out[i], static_cast<const float*>(data.dynamicData) + i * 4, 12);
            }
            return out;
        }

        // The points the game builds a dynamic mesh from after a face change. Null: this mesh has none.
        RE::NiPoint3* FacePoints(RE::BSGeometry* a_geo, std::size_t a_count)
        {
            const auto fod = reinterpret_cast<std::byte*>(a_geo->GetExtraData("FOD"));
            return fod && *reinterpret_cast<std::uint32_t*>(fod + 0x24) == a_count ? *reinterpret_cast<RE::NiPoint3**>(fod + 0x18) : nullptr;
        }

        // The points of a_geo as its mod's file has them. Null: not found there.
        const Places* FilePoints(const char* a_mesh, RE::BSGeometry* a_geo, std::size_t a_count)
        {
            struct Shape
            {
                std::string name;
                Places      points;
            };
            static std::map<std::string, std::vector<Shape>> files;
            if (!a_mesh || !*a_mesh || !RealMenu::CodeIs(RealMenu::kNiStreamCtor, RealMenu::kNiStreamCtorBytes)) {
                return nullptr;
            }
            const auto [it, fresh] = files.try_emplace(RealMenu::Lower(a_mesh));
            if (fresh) {
                GameFile file("Meshes\\" + RealMenu::LoadableMesh(a_mesh));
                if ((*file).good()) {
                    RealMenu::StreamMem mem;
                    auto                load = RealMenu::NewStream(mem);
                    if (load->Load1(&*file) && load->topObjects.size() > 0 && load->topObjects[0]) {
                        if (auto root = netimmerse_cast<RE::NiAVObject*>(load->topObjects[0].get())) {
                            RE::BSVisit::TraverseScenegraphGeometries(root, [&](RE::BSGeometry* a_shape) {
                                const auto skin = a_shape->GetGeometryRuntimeData().skinInstance.get();
                                const auto dyn = Dynamic(a_shape);
                                auto       points = dyn ? DynamicPoints(dyn) : PartitionPoints(skin ? skin->skinPartition.get() : nullptr);
                                it->second.push_back({ a_shape->name.c_str() ? a_shape->name.c_str() : "", std::move(points) });
                                return RE::BSVisit::BSVisitControl::kContinue;
                            });
                        }
                        static std::vector<RE::NiPointer<RE::NiObject>> keepAlive;  // its materials stay in the game's pool
                        keepAlive.emplace_back(load->topObjects[0]);
                    }
                    RealMenu::FreeStream(load);
                }
            }
            const Places* found = nullptr;
            int           same = 0;
            for (const auto& shape : it->second) {
                if (shape.points.size() == a_count) {
                    if (a_geo->name.c_str() && shape.name == a_geo->name.c_str()) {
                        return &shape.points;
                    }
                    found = &shape.points;
                    ++same;
                }
            }
            return same == 1 ? found : nullptr;
        }

        // How far each of a_points goes.
        Places Steps(const Places& a_points, const HairShell::Fit& a_fit, const RE::NiTransform& a_bind)
        {
            Places     out(a_points.size());
            const auto back = a_bind.rotate.Transpose();
            for (std::size_t i = 0; i < out.size(); ++i) {
                const auto was = ToBone(a_bind, a_points[i]);
                const auto now = a_fit({ was.x, was.y, was.z });
                out[i] = back * (RE::NiPoint3(now[0], now[1], now[2]) - was) / a_bind.scale;
            }
            return out;
        }

        // a_steps times a_share added to a dynamic mesh.
        void Shift(RE::BSDynamicTriShape* a_dyn, const Places& a_steps, float a_share)
        {
            if (a_dyn->GetTrishapeRuntimeData().vertexCount != a_steps.size()) {
                return;
            }
            auto& data = a_dyn->GetDynamicTrishapeRuntimeData();
            auto  face = FacePoints(a_dyn, a_steps.size());
            RE::BSSpinLockGuard lock(data.lock);
            for (std::size_t i = 0; i < a_steps.size(); ++i) {
                const auto step = a_steps[i] * a_share;
                auto       at = static_cast<float*>(data.dynamicData) + i * 4;
                at[0] += step.x;
                at[1] += step.y;
                at[2] += step.z;
                if (face) {
                    face[i] += step;
                }
            }
        }

        // a_skin draws a_part's points from now on. False: the game is using it, try again later.
        bool Use(RE::NiSkinInstance* a_skin, const RE::NiPointer<RE::NiSkinPartition>& a_part)
        {
            const auto lock = reinterpret_cast<::CRITICAL_SECTION*>(&a_skin->lock);
            if (!::TryEnterCriticalSection(lock)) {
                return false;
            }
            a_skin->skinPartition = a_part;
            ::LeaveCriticalSection(lock);
            return true;
        }

        // a_buff, a copy nobody draws yet, gets a graphics buffer with its points as they are now. A new one: writing into one needs the game's
        // renderer lock, and the main thread can hold that while it waits for this very thread (SKSE's tasks and scripts run on a job thread).
        bool NewBuffer(RE::BSGraphics::TriShape* a_buff, const D3D11_BUFFER_DESC& a_desc)
        {
            const auto    old = reinterpret_cast<::ID3D11Buffer*>(a_buff->vertexBuffer);
            ID3D11Device* device = nullptr;
            old->GetDevice(&device);
            if (!device) {
                return false;
            }
            D3D11_SUBRESOURCE_DATA data{};
            data.pSysMem = a_buff->rawVertexData;
            ::ID3D11Buffer* made = nullptr;
            const bool      ok = SUCCEEDED(device->CreateBuffer(&a_desc, &data, &made)) && made;
            device->Release();
            if (ok) {
                a_buff->vertexBuffer = reinterpret_cast<RE::ID3D11Buffer*>(made);
                old->Release();
            }
            return ok;
        }

        // A copy of a_part for one actor, its points at a_points moved by a_steps. Null + a_why: can't be made.
        RE::NiPointer<RE::NiSkinPartition> Moved(RE::NiSkinPartition* a_part, const Places& a_points, const Places& a_steps, const char*& a_why)
        {
            RE::NiPointer<RE::NiObject> copy;
            a_part->CreateDeepCopy(copy);
            RE::NiPointer<RE::NiSkinPartition> out(netimmerse_cast<RE::NiSkinPartition*>(copy.get()));
            if (!out || out.get() == a_part || out->vertexCount != a_points.size() || out->numPartitions != a_part->numPartitions) {
                a_why = "no copy of its points";
                return {};
            }
            const auto stride = Stride(out->partitions[0].vertexDesc);
            for (std::uint32_t p = 0; p < out->numPartitions; ++p) {
                const auto was = a_part->partitions[p].buffData, now = out->partitions[p].buffData;
                if (!was || !now || was == now || !now->rawVertexData || !now->vertexBuffer || was->vertexBuffer == now->vertexBuffer ||
                    Stride(out->partitions[p].vertexDesc) != stride) {
                    a_why = "its copy is not a copy of its own";
                    return {};
                }
                D3D11_BUFFER_DESC desc{};
                reinterpret_cast<::ID3D11Buffer*>(now->vertexBuffer)->GetDesc(&desc);
                if (desc.ByteWidth != a_points.size() * stride) {
                    a_why = "its points are kept in another way";
                    return {};
                }
                for (std::size_t i = 0; i < a_points.size(); ++i) {
                    const auto at = a_points[i] + a_steps[i];
                    std::memcpy(now->rawVertexData + i * stride, &at, 12);
                }
                if (!NewBuffer(now, desc)) {
                    a_why = "no graphics buffer for it";
                    return {};
                }
            }
            return out;
        }

        // The hair as its mod made it. False: try again later.
        bool Undo(const Done& a_done)
        {
            const auto skin = a_done.geo->GetGeometryRuntimeData().skinInstance.get();
            if (a_done.fitted) {
                return !skin || skin->skinPartition != a_done.fitted || Use(skin, a_done.own);
            }
            if (const auto dyn = Dynamic(a_done.geo.get())) {
                Shift(dyn, a_done.steps, -1.0f);
                HairPos::HairShifted(a_done.geo.get(), a_done.steps, -1.0f);
            }
            return true;
        }

        // Still there? The game or another mod can have put the hair's own points back.
        void Keep(Done& a_done)
        {
            const auto skin = a_done.geo->GetGeometryRuntimeData().skinInstance.get();
            if (a_done.fitted) {
                if (skin && skin->skinPartition == a_done.own) {
                    Use(skin, a_done.fitted);
                }
                return;
            }
            const auto dyn = Dynamic(a_done.geo.get());
            if (!dyn || a_done.steps.empty() || dyn->GetTrishapeRuntimeData().vertexCount != a_done.steps.size()) {
                return;
            }
            RE::NiPoint3 now;
            {
                auto&               data = dyn->GetDynamicTrishapeRuntimeData();
                RE::BSSpinLockGuard lock(data.lock);
                std::memcpy(&now, static_cast<const float*>(data.dynamicData) + a_done.probe * 4, 12);
            }
            const auto face = FacePoints(dyn, a_done.steps.size());
            if (now.GetSquaredDistance(a_done.first) < 1e-6f && (!face || face[a_done.probe].GetSquaredDistance(a_done.first) < 1e-6f)) {
                Shift(dyn, a_done.steps, 1.0f);
            }
        }

        // Fits a hair mesh seen for the first time. a_why: why not; null: try again later.
        bool Put(RE::Actor* a_actor, RE::BSGeometry* a_geo, const char* a_mesh, const HairShell::Fit& a_fit, const char*& a_why)
        {
            RE::NiTransform bind;
            const auto      skin = a_geo->GetGeometryRuntimeData().skinInstance.get();
            if (!skin || !skin->skinPartition || !OnHead(a_geo, bind) || !(bind.scale > 0.01f)) {
                a_why = "it is not on the head's bone";
                return false;
            }
            Done done;
            done.geo.reset(a_geo);
            done.fit = &a_fit;
            const auto dyn = Dynamic(a_geo);
            const auto now = dyn ? DynamicPoints(dyn) : PartitionPoints(skin->skinPartition.get());
            if (now.empty()) {
                a_why = "its points can't be read";
                return false;
            }
            const auto face = dyn ? FacePoints(dyn, now.size()) : nullptr;
            const auto file = MovedAlready(a_actor, dyn != nullptr) ? FilePoints(a_mesh, a_geo, now.size()) : nullptr;
            const auto& points = file ? *file : now;
            auto        steps = Steps(points, a_fit, bind);
            if (std::ranges::any_of(steps, [](const auto& a_s) { return !std::isfinite(a_s.x + a_s.y + a_s.z) || a_s.SqrLength() > 900.0f; })) {
                a_why = "it is not where a hair is";
                return false;
            }
            if (!dyn) {
                done.own = skin->skinPartition;
                done.fitted = Moved(skin->skinPartition.get(), points, steps, a_why);
                if (!done.fitted) {
                    return false;
                }
                if (!Use(skin, done.fitted)) {
                    a_why = nullptr;
                    return false;
                }
            } else {
                if (!face && file) {  // moved already? back to its own place, the other mod starts again from the fitted one
                    Places home(now.size());
                    for (std::size_t i = 0; i < home.size(); ++i) {
                        home[i] = points[i] - now[i];
                    }
                    Shift(dyn, home, 1.0f);
                }
                done.probe = static_cast<std::size_t>(std::ranges::max_element(steps, {}, [](const auto& a_s) { return a_s.SqrLength(); }) - steps.begin());
                done.first = face ? face[done.probe] : points[done.probe];
                Shift(dyn, steps, 1.0f);
                done.steps = std::move(steps);
            }
            g_done[a_geo] = std::move(done);
            return true;
        }

        // A mesh made only for physics.
        bool Collision(RE::BSGeometry* a_geo)
        {
            return _strnicmp(a_geo->name.c_str() ? a_geo->name.c_str() : "", "Virtual", 7) == 0 ||
                   !a_geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect];
        }

        // a_actor's hair. The caller holds g_working.
        void Follow(RE::Actor* a_actor, bool a_on)
        {
            const auto base = a_actor && a_actor->Is3DLoaded() ? a_actor->GetActorBase() : nullptr;
            const auto node = base && (a_on || !g_done.empty()) ? a_actor->GetFaceNode() : nullptr;
            const auto face = node ? RealMenu::FaceOn(base, a_actor->GetRace()) : nullptr;
            if (!face || !face->GetFile(0) || RaceList::OfTheGame(face->GetFile(0))) {
                return;
            }
            const auto own = RealMenu::OwnPartsOf(base);
            const auto has = [own](RE::BGSHeadPart* a_part) { return own && std::ranges::find(*own, a_part) != own->end(); };
            // Name of a mesh -> the part it is of and the hair that part comes with
            std::map<std::string_view, std::pair<RE::BGSHeadPart*, RE::BGSHeadPart*>> parts;
            const auto add = [&](RE::BGSHeadPart* a_part) {
                if (!a_part || a_part->type.get() != T::kHair || (has(face) && has(a_part))) {
                    return;  // the look its author made
                }
                parts.try_emplace(a_part->formEditorID.c_str(), a_part, a_part);
                for (auto extra : a_part->extraParts) {
                    if (extra) {
                        parts.try_emplace(extra->formEditorID.c_str(), extra, a_part);
                    }
                }
            };
            for (std::int8_t i = 0; base->headParts && i < base->numHeadParts; ++i) {
                add(base->headParts[i]);
            }
            if (parts.empty()) {
                return;
            }
            RE::BSGeometry*              head = nullptr;
            std::vector<RE::BSGeometry*> hairs;
            RE::BSVisit::TraverseScenegraphGeometries(node, [&](RE::BSGeometry* a_geo) {
                if (face->formEditorID == a_geo->name) {
                    head = a_geo;
                } else {
                    hairs.push_back(a_geo);
                }
                return RE::BSVisit::BSVisitControl::kContinue;
            });
            for (const auto geo : hairs) {
                auto it = parts.end();
                for (RE::NiAVObject* up = geo; up && up != node && it == parts.end(); up = up->parent) {
                    it = parts.find(up->name.c_str() ? up->name.c_str() : "");
                }
                if (it == parts.end() || Collision(geo)) {
                    continue;
                }
                const auto [part, hair] = it->second;
                const auto fit = a_on && head ? FitFor(hair, face, head, base->IsFemale(), a_actor->GetRace()) : nullptr;
                if (const auto done = g_done.find(geo); done != g_done.end()) {
                    if (done->second.fit == fit) {
                        Keep(done->second);
                        continue;
                    }
                    if (a_on && !head) {
                        continue;
                    }
                    if (!Undo(done->second)) {
                        continue;
                    }
                    g_done.erase(done);
                }
                if (!fit || g_left.contains(geo)) {
                    continue;
                }
                // Another mesh of the same hair can share its points, and they are moved already
                const auto skin = geo->GetGeometryRuntimeData().skinInstance.get();
                const auto points = skin ? skin->skinPartition.get() : nullptr;
                if (!Dynamic(geo) && points && std::ranges::any_of(g_done, [points](const auto& a_d) { return a_d.second.fitted.get() == points; })) {
                    continue;
                }
                const char* why = "";
                const auto  start = Upkeep::Clock::now();
                const bool  put = Put(a_actor, geo, part->GetModel(), *fit, why);
                const auto  ms = std::chrono::duration<double, std::milli>(Upkeep::Clock::now() - start).count();
                static int  slow = 0;
                if (ms > 15.0 && slow++ < 30) {
                    logger::info("HairFit: '{}' took {:.0f} ms", it->first, ms);
                }
                if (!put && !why) {
                    continue;
                }
                if (!put) {
                    if (g_left.size() > 1000) {
                        g_left.clear();
                    }
                    g_left.insert(geo);
                }
                static std::set<std::pair<RE::FormID, std::string>> logged;  // once per actor and mesh
                if (logged.size() < 500 && logged.emplace(a_actor->GetFormID(), it->first).second) {
                    logger::info("HairFit: {} [{:08X}] - '{}' {}{}", a_actor->GetDisplayFullName(), a_actor->GetFormID(), it->first,
                        put ? Dynamic(geo) ? "fitted to its head (dynamic mesh)" : "fitted to its head (a copy of its own)" : "not fitted: ", why);
                }
            }
        }
    }

    void Now(RE::Actor* a_actor)
    {
        if (a_actor && Hotkey::GetOption(Hotkey::Option::kHairFit)) {
            if (const std::unique_lock working(g_working, std::try_to_lock); working) {
                Follow(a_actor, true);
            }
        }
    }

    void Start()
    {
        std::thread([]() {
            auto waiting = std::make_shared<std::atomic<bool>>(false);
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(g_menu ? 16 : 100));  // at once while hairs are picked
                if (!waiting->exchange(true)) {  // never more than one in the queue
                    SKSE::GetTaskInterface()->AddTask([waiting]() {
                        *waiting = false;
                        const std::unique_lock working(g_working, std::try_to_lock);
                        if (!working) {
                            return;
                        }
                        const auto ui = RE::UI::GetSingleton();
                        g_menu = ui && ui->IsMenuOpen(RE::RaceSexMenu::MENU_NAME);
                        const bool on = Hotkey::GetOption(Hotkey::Option::kHairFit);
                        if (!on && g_done.empty()) {
                            return;
                        }
                        const Upkeep::Run run;
                        std::erase_if(g_done, [](const auto& a_d) { return a_d.second.geo->GetRefCount() <= 1; });  // its head is gone
                        Follow(RE::PlayerCharacter::GetSingleton(), on);
                        if (const auto lists = RE::ProcessLists::GetSingleton()) {
                            for (auto* handles : { &lists->highActorHandles, &lists->middleHighActorHandles }) {
                                for (auto& handle : *handles) {
                                    Follow(handle.get().get(), on);
                                }
                            }
                        }
                    });
                }
            }
        }).detach();
    }
}
