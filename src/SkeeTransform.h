#pragma once

// SkeeTransform - RaceMenu's (skee64) interface for bone positions, turns and sizes; the order of the functions is skee's.
namespace RaceSwitch
{
    // skee's INiTransformInterface (IPluginInterface first), up to UpdateNodeTransforms (all of it).
    class INiTransform
    {
    public:
        struct Position
        {
            float x, y, z;
        };
        struct Rotation
        {
            float heading, attitude, bank;
        };
        // skee's NodeVisitor: one call per node + key + component.
        class NodeVisitor
        {
        public:
            virtual bool VisitPosition(const char* a_node, const char* a_key, Position& a_position) = 0;
            virtual bool VisitRotation(const char* a_node, const char* a_key, Rotation& a_rotation) = 0;
            virtual bool VisitScale(const char* a_node, const char* a_key, float a_scale) = 0;
            virtual bool VisitScaleMode(const char* a_node, const char* a_key, std::uint32_t a_mode) = 0;
        };
        using Ref = RE::TESObjectREFR*;
        virtual ~INiTransform() = default;
        virtual std::uint32_t GetVersion() = 0;
        virtual void          Revert() = 0;
        virtual bool          HasNodeTransformPosition(Ref, bool, bool, const char*, const char*) = 0;
        virtual bool          HasNodeTransformRotation(Ref, bool, bool, const char*, const char*) = 0;
        virtual bool          HasNodeTransformScale(Ref, bool, bool, const char*, const char*) = 0;
        virtual bool          HasNodeTransformScaleMode(Ref, bool, bool, const char*, const char*) = 0;
        virtual void          AddNodeTransformPosition(Ref, bool, bool, const char*, const char*, Position&) = 0;
        virtual void          AddNodeTransformRotation(Ref, bool, bool, const char*, const char*, Rotation&) = 0;
        virtual void          AddNodeTransformScale(Ref, bool, bool, const char*, const char*, float) = 0;
        virtual void          AddNodeTransformScaleMode(Ref, bool, bool, const char*, const char*, std::uint32_t) = 0;
        virtual Position      GetNodeTransformPosition(Ref, bool, bool, const char*, const char*) = 0;
        virtual Rotation      GetNodeTransformRotation(Ref, bool, bool, const char*, const char*) = 0;
        virtual float         GetNodeTransformScale(Ref, bool, bool, const char*, const char*) = 0;
        virtual std::uint32_t GetNodeTransformScaleMode(Ref, bool, bool, const char*, const char*) = 0;
        virtual bool          RemoveNodeTransformPosition(Ref, bool, bool, const char*, const char*) = 0;
        virtual bool          RemoveNodeTransformRotation(Ref, bool, bool, const char*, const char*) = 0;
        virtual bool          RemoveNodeTransformScale(Ref, bool, bool, const char*, const char*) = 0;
        virtual bool          RemoveNodeTransformScaleMode(Ref, bool, bool, const char*, const char*) = 0;
        virtual bool          RemoveNodeTransform(Ref, bool a_firstPerson, bool a_female, const char* a_node, const char* a_key) = 0;
        virtual void          RemoveAllReferenceTransforms(Ref) = 0;
        virtual bool          GetOverrideNodeTransform(Ref, bool, bool, const char*, const char*, std::uint16_t, RE::NiTransform*) = 0;
        virtual void          UpdateNodeAllTransforms(Ref) = 0;
        virtual void          VisitNodes(Ref a_ref, bool a_firstPerson, bool a_female, NodeVisitor& a_visitor) = 0;
        virtual void          UpdateNodeTransforms(Ref a_ref, bool a_firstPerson, bool a_female, const char* a_node) = 0;
    };
}
