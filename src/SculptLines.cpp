// SculptLines - RaceMenu's Sculpt tab: the coloured lines on the preview head flickered (thick / thin from frame to frame).
// Why: RaceMenu's line shader (wireframe_ps.hlsl) has 'float LineWidth = 1.5;'. Without 'static' that is a value the program has
// to hand over: Direct3D ignores the 1.5 and reads it from pixel shader constant buffer slot 1. RaceMenu never fills that slot, so
// the width is the first number of whatever the game drew last.
// What this does: a buffer with 1.5 is in slot 1 while RaceMenu draws, then the game's own one is put back. The game sets the slot
// again for each of its own draws. RaceMenu's files stay as they are.

#include "SculptLines.h"

#include "Skee.h"

#include <d3d11.h>

namespace SculptLines
{
    namespace
    {
        constexpr std::size_t kPostDisplay = 6;    // IMenu::PostDisplay, the function RaceMenu draws the preview in
        constexpr UINT        kSlot = 1;           // where the shader reads LineWidth
        constexpr float       kLineWidth = 1.5f;   // the width RaceMenu's shader asks for

        using Draw = void (*)(RE::IMenu*);
        Draw                 g_original = nullptr;
        ID3D11DeviceContext* g_context = nullptr;  // the game's, kept for the run
        ID3D11Buffer*        g_width = nullptr;    // kLineWidth, 16 bytes
        bool                 g_tried = false;

        // The game's Direct3D context if a_context is one (its place in the renderer is not checked for every game version), else null.
        ID3D11DeviceContext* Checked(ID3D11DeviceContext* a_context)
        {
            __try {
                void* same = nullptr;
                if (a_context && a_context->QueryInterface(__uuidof(ID3D11DeviceContext), &same) == S_OK && same) {
                    static_cast<IUnknown*>(same)->Release();
                    return a_context;
                }
            } __except (EXCEPTION_EXECUTE_HANDLER) {
            }
            return nullptr;
        }

        // Makes the buffer with the line width (first frame). False if it can't: RaceMenu then draws as without this mod.
        bool Ready()
        {
            if (g_tried) {
                return g_width != nullptr;
            }
            g_tried = true;
            auto renderer = RE::BSGraphics::Renderer::GetSingleton();
            g_context = renderer ? Checked(renderer->data.context) : nullptr;
            ID3D11Device* device = nullptr;
            if (g_context) {
                g_context->GetDevice(&device);
            }
            if (device) {
                const float            values[4] = { kLineWidth, 0.0f, 0.0f, 0.0f };
                D3D11_BUFFER_DESC      desc{ sizeof(values), D3D11_USAGE_IMMUTABLE, D3D11_BIND_CONSTANT_BUFFER, 0, 0, 0 };
                D3D11_SUBRESOURCE_DATA data{ values, 0, 0 };
                if (FAILED(device->CreateBuffer(&desc, &data, &g_width))) {
                    g_width = nullptr;
                }
                device->Release();
            }
            if (g_width) {
                logger::info("SculptLines: the Sculpt tab's lines keep one width ({})", kLineWidth);
            } else {
                logger::info("SculptLines: no Direct3D buffer - the Sculpt tab's lines can flicker, as in RaceMenu itself");
            }
            return g_width != nullptr;
        }

        // RaceMenu's draw (preview head, then the menu) with the line width in its slot.
        void Thunk(RE::IMenu* a_menu)
        {
            if (!Ready()) {
                g_original(a_menu);
                return;
            }
            ID3D11Buffer* before = nullptr;
            g_context->PSGetConstantBuffers(kSlot, 1, &before);
            g_context->PSSetConstantBuffers(kSlot, 1, &g_width);
            g_original(a_menu);
            g_context->PSSetConstantBuffers(kSlot, 1, &before);
            if (before) {
                before->Release();
            }
        }
    }

    void Install(RE::IMenu* a_menu)
    {
        if (g_original || !a_menu || !Skee::Base()) {
            return;
        }
        const auto slot = *reinterpret_cast<std::uintptr_t*>(a_menu) + kPostDisplay * sizeof(std::uintptr_t);
        g_original = *reinterpret_cast<Draw*>(slot);
        REL::safe_write(slot, reinterpret_cast<std::uintptr_t>(&Thunk));
    }
}
