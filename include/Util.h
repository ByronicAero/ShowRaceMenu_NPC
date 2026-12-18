#pragma once

// Util - small game helpers several files used to keep their own copy of (merged 0.5.131). Included by PCH.h.
// The plain text helpers (util::Lower / Hex / NowMs) are in TextUtil.h.

namespace util
{
    // a_fn on the main thread after a_ms.
    inline void After(int a_ms, std::function<void()> a_fn)
    {
        std::thread([a_ms, fn = std::move(a_fn)]() mutable {
            std::this_thread::sleep_for(std::chrono::milliseconds(a_ms));
            SKSE::GetTaskInterface()->AddTask(std::move(fn));
        }).detach();
    }

    // Name of a loaded texture ("-" for none).
    inline std::string TexName(RE::NiSourceTexture* a_tex)
    {
        return a_tex && a_tex->name.c_str() && *a_tex->name.c_str() ? a_tex->name.c_str() : "-";
    }

    // The actor's loaded face: geometry, its lighting shader property and material (all null if none).
    struct Face
    {
        RE::BSGeometry*                   geo = nullptr;
        RE::BSLightingShaderProperty*     shader = nullptr;
        RE::BSLightingShaderMaterialBase* mat = nullptr;
    };

    // The face of a_actor's loaded head (empty Face if none).
    inline Face FaceOf(RE::Actor* a_actor)
    {
        Face f;
        auto obj = a_actor ? a_actor->GetHeadPartObject(RE::BGSHeadPart::HeadPartType::kFace) : nullptr;
        f.geo = obj ? obj->AsGeometry() : nullptr;
        auto prop = f.geo ? f.geo->GetGeometryRuntimeData().properties[RE::BSGeometry::States::kEffect].get() : nullptr;
        f.shader = prop ? netimmerse_cast<RE::BSLightingShaderProperty*>(prop) : nullptr;
        f.mat = f.shader ? static_cast<RE::BSLightingShaderMaterialBase*>(f.shader->material) : nullptr;
        return f;
    }
}
