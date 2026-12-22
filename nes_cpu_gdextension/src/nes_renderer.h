#ifndef NES_RENDERER_H
#define NES_RENDERER_H

#include <godot_cpp/classes/texture_rect.hpp>
#include <godot_cpp/classes/node.hpp>
#include <godot_cpp/classes/image.hpp>
#include <godot_cpp/classes/image_texture.hpp>
#include <godot_cpp/variant/node_path.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>
#include <godot_cpp/variant/packed_color_array.hpp>
#include <godot_cpp/variant/color.hpp>
#include <vector>
#include <cstdint>

namespace godot {

class NESPPU;

class NESRenderer : public TextureRect {
    GDCLASS(NESRenderer, TextureRect)

private:
    NodePath ppu_path = NodePath("../CPU/PPU");
    Node *ppu = nullptr;
    NESPPU *native_ppu = nullptr;
    Ref<Image> framebuffer;
    Ref<ImageTexture> framebuffer_texture;
    int last_frame = -1;
    PackedByteArray pattern_ram;
    PackedByteArray nametable_ram;
    PackedByteArray palette_ram;
    PackedByteArray oam;
    int control = 0;
    int mask = 0;
    int status = 0;
    int scroll_x = 0;
    int scroll_y = 0;
    int temporary_address = 0;
    int vram_address = 0;

    std::vector<uint8_t> background_opaque = std::vector<uint8_t>(256 * 240, 0);
    int frame_width = 256;
    int frame_height = 240;
    int mirroring = 0;
    bool four_screen = false;
    PackedInt32Array scanline_scroll_x;
    PackedInt32Array scanline_scroll_y;
    PackedInt32Array scanline_vram_address;
    PackedInt32Array scanline_fine_x;

    static Color nes_color(int index);
    int read_nametable(int address) const;
    int read_palette(int address) const;
    int pattern_pixel(int tile_index, int px, int py, bool sprite_table_8x8) const;
    int background_pixel(int x, int y, int &palette_number) const;
    void render_frame();
    void render_background();
    void render_sprites();
    bool ppu_signal_connected = false;
    void connect_to_ppu();
    void _on_scanline_started(int y);
    void refresh_ppu_state();
    void render_scanline(int y);
    void render_background_scanline(int y);
    void render_sprites_scanline(int y);

protected:
    static void _bind_methods();

public:
    NESRenderer() = default;
    ~NESRenderer() = default;
    void _ready() override;
    void _process(double delta) override;
    void set_ppu_path(const NodePath &path);
    NodePath get_ppu_path() const;
    void render_now();
};

} // namespace godot
#endif
