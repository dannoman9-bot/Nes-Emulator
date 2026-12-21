#include "nes_renderer.h"
#include <vector>
#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/variant/utility_functions.hpp>
#include <algorithm>
#include <cstdint>

using namespace godot;

void NESRenderer::_bind_methods() {
    ClassDB::bind_method(D_METHOD("set_ppu_path", "path"), &NESRenderer::set_ppu_path);
    ClassDB::bind_method(D_METHOD("get_ppu_path"), &NESRenderer::get_ppu_path);
    ClassDB::bind_method(D_METHOD("render_now"), &NESRenderer::render_now);
    ADD_PROPERTY(PropertyInfo(Variant::NODE_PATH, "ppu_path", PROPERTY_HINT_NODE_PATH_VALID_TYPES, "Node"), "set_ppu_path", "get_ppu_path");
    ClassDB::bind_method(
    D_METHOD("_on_scanline_started", "y"),
    &NESRenderer::_on_scanline_started
);
}

void NESRenderer::_ready() {
    set_stretch_mode(TextureRect::STRETCH_SCALE);

    framebuffer = Image::create(
        frame_width,
        frame_height,
        false,
        Image::FORMAT_RGBA8
    );

    if (framebuffer.is_null()) {
        UtilityFunctions::push_error(
            "NESRenderer: failed to create framebuffer."
        );
        return;
    }

    framebuffer->fill(Color(0, 0, 0, 1));

    framebuffer_texture = ImageTexture::create_from_image(framebuffer);
    set_texture(framebuffer_texture);

    ppu = Object::cast_to<Node>(get_node_or_null(ppu_path));

    if (ppu == nullptr) {
        UtilityFunctions::push_warning(
            "NESRenderer: PPU node not found. Set ppu_path to the native NESPPU node."
        );
    } else {
        connect_to_ppu();
    }

    set_process(true);
}

void NESRenderer::_process(double) {
    if (ppu == nullptr) {
        ppu = Object::cast_to<Node>(get_node_or_null(ppu_path));

        if (ppu != nullptr) {
            connect_to_ppu();
        }
    }
}

void NESRenderer::connect_to_ppu() {
    if (ppu == nullptr || ppu_signal_connected) {
        return;
    }

    Callable callback = callable_mp(
        this,
        &NESRenderer::_on_scanline_started
    );

    Error error = ppu->connect("scanline_started", callback);

    if (error == OK) {
        ppu_signal_connected = true;
    } else {
        UtilityFunctions::push_error(
            "NESRenderer: failed to connect to PPU scanline signal."
        );
    }
}

void NESRenderer::_on_scanline_started(int y) {
    render_scanline(y);
}

void NESRenderer::set_ppu_path(const NodePath &path) {
    ppu_path = path;
    ppu = nullptr;
}
NodePath NESRenderer::get_ppu_path() const { return ppu_path; }
void NESRenderer::render_now() { if (ppu != nullptr) render_frame(); }

Color NESRenderer::nes_color(int index) {
    // Common 2C02 palette approximation; color emphasis and composite artifacts are not modeled.
    static const uint8_t rgb[64][3] = {
        {84,84,84},{0,30,116},{8,16,144},{48,0,136},{68,0,100},{92,0,48},{84,4,0},{60,24,0},
        {32,42,0},{8,58,0},{0,64,0},{0,60,0},{0,50,60},{0,0,0},{0,0,0},{0,0,0},
        {152,150,152},{8,76,196},{48,50,236},{92,30,228},{136,20,176},{160,20,100},{152,34,32},{120,60,0},
        {84,90,0},{40,114,0},{8,124,0},{0,118,40},{0,102,120},{0,0,0},{0,0,0},{0,0,0},
        {236,238,236},{76,154,236},{120,124,236},{176,98,236},{228,84,236},{236,88,180},{236,106,100},{212,136,32},
        {160,170,0},{116,196,0},{76,208,32},{56,204,108},{56,180,204},{60,60,60},{0,0,0},{0,0,0},
        {236,238,236},{168,204,236},{188,188,236},{212,178,236},{236,174,236},{236,174,212},{236,180,176},{228,196,144},
        {204,210,120},{180,222,120},{168,226,144},{152,226,180},{160,214,228},{160,162,160},{0,0,0},{0,0,0}
    };
    index &= 0x3F;
    return Color((float)rgb[index][0] / 255.0f, (float)rgb[index][1] / 255.0f, (float)rgb[index][2] / 255.0f, 1.0f);
}

int NESRenderer::read_nametable(int address) const {
    address = (address - 0x2000) & 0x0FFF;
    int table = address / 0x400;
    int offset = address & 0x3FF;
    int physical_table;
      
    if (four_screen) {
        physical_table = table;
    } else if (mirroring == 0) {
        physical_table = table / 2;
    } else {
        physical_table = table % 2;
    }
      
    int physical = physical_table * 0x400 + offset;  
    if (nametable_ram.size() < 0x800) return 0;
    if (physical < 0 || physical >= 0x800) {
        UtilityFunctions::print(
            "NAMETABLE ADDRESS OUT OF RANGE: ", physical,
            " | table: ", table,
            " | physical_table: ", physical_table
        );
    }
    return nametable_ram[physical & 0x7FF];
}

int NESRenderer::read_palette(int address) const {
    int index = address & 0x1F;
    if (index == 0x10 || index == 0x14 || index == 0x18 || index == 0x1C) index -= 0x10;
    if (palette_ram.size() < 0x20) return 0;
    return palette_ram[index] & 0x3F;
}

int NESRenderer::pattern_pixel(int tile_index, int px, int py, bool sprite_table_8x8) const {
    int table_base = sprite_table_8x8 ? ((control & 0x08) ? 0x1000 : 0) : ((control & 0x10) ? 0x1000 : 0);
    int address = table_base + (tile_index & 0xFF) * 16 + (py & 7);
    int lo = pattern_ram[address & 0x1FFF];
    int hi = pattern_ram[(address + 8) & 0x1FFF];
    int bit = 7 - (px & 7);
    return ((lo >> bit) & 1) | (((hi >> bit) & 1) << 1);
}


int NESRenderer::background_pixel(int x, int y, int &palette_number) const {
    const int base_table_x = control & 1;
    const int base_table_y = (control >> 1) & 1;

    const int world_x = x + scroll_x;
    const int world_y = y + scroll_y;

    const int table_x = (base_table_x + world_x / 256) & 1;
    const int table_y = (base_table_y + world_y / 240) & 1;

    const int local_x = world_x % 256;
    const int local_y = world_y % 240;

    const int table_address =
        0x2000 + (table_y * 2 + table_x) * 0x400;

    const int tile_x = local_x / 8;
    const int tile_y = local_y / 8;

    const int tile = read_nametable(
        table_address + tile_y * 32 + tile_x
    );

    const int pixel = pattern_pixel(
        tile, local_x & 7, local_y & 7, false
    );

    if (pixel == 0) {
        palette_number = 0;
        return 0;
    }

    const int attribute_address =
        table_address + 0x3C0
        + (tile_y / 4) * 8 + tile_x / 4;

    const int attribute = read_nametable(attribute_address);
    const int shift = ((tile_y & 2) << 1) | (tile_x & 2);

    palette_number = (attribute >> shift) & 3;
    if (x == 0 || x == 255) {
        UtilityFunctions::print(
            "X=", x,
            " scroll=", scroll_x,
            " world_x=", world_x,
            " table_x=", table_x,
            " table_y=", table_y,
            " mirroring=", mirroring
        );
    }
    return pixel;
}


void NESRenderer::refresh_ppu_state() {
    pattern_ram = ppu->get("pattern_ram");
    nametable_ram = ppu->get("nametable_ram");
    palette_ram = ppu->get("palette_ram");
    mirroring = ppu->call("get_mirroring");
    four_screen = ppu->call("get_four_screen");
    oam = ppu->get("oam");

    control = (int)ppu->get("control");
    mask = (int)ppu->get("mask");
    status = (int)ppu->get("status");

    scroll_x = (int)ppu->get("scroll_x");
    scroll_y = (int)ppu->get("scroll_y");
}

void NESRenderer::render_scanline(int y) {
    if (ppu == nullptr ||
        framebuffer.is_null() ||
        framebuffer_texture.is_null()) {
        return;
    }

    if (y < 0 || y >= frame_height) {
        return;
    }

    const int current_frame = (int)ppu->get("frame");

    // The PPU has entered a new frame.
    // Upload the previous completed framebuffer first.
    if (current_frame != last_frame) {
        if (last_frame != -1) {
            framebuffer_texture->update(framebuffer);
            set_texture(framebuffer_texture);
        }

        last_frame = current_frame;

        std::fill(
            background_opaque.begin(),
            background_opaque.end(),
            0
        );
    }

    refresh_ppu_state();

    render_background_scanline(y);
    render_sprites_scanline(y);
}

void NESRenderer::render_background_scanline(int y) {
    const bool show_background = (mask & 0x08) != 0;
    const bool show_left = (mask & 0x02) != 0;

    const Color backdrop = nes_color(read_palette(0x3F00));

    for (int x = 0; x < frame_width; ++x) {
        const int index = y * frame_width + x;

        Color color = backdrop;
        background_opaque[index] = 0;

        if (show_background && (x >= 8 || show_left)) {
            int palette_number = 0;

            const int pixel = background_pixel(
                x,
                y,
                palette_number
            );

            if (pixel != 0) {
                background_opaque[index] = 1;

                const int color_index = read_palette(
                    0x3F00 + palette_number * 4 + pixel
                );

                color = nes_color(color_index);
            }
        }

        framebuffer->set_pixel(x, y, color);
    }
}

void NESRenderer::render_sprites_scanline(int y) {
    if ((mask & 0x10) == 0 ||
        oam.size() < 256 ||
        pattern_ram.size() < 0x2000) {
        return;
    }

    const bool show_left = (mask & 0x04) != 0;
    const bool sprites_8x16 = (control & 0x20) != 0;
    const int height = sprites_8x16 ? 16 : 8;

    std::vector<int> scanline_sprites;
    scanline_sprites.reserve(8);

    bool sprite_overflow = false;
    bool sprite_zero_hit = false;

    // Find the sprites belonging to this scanline.
    for (int i = 0; i < 64; ++i) {
        const int sy = static_cast<int>(oam[i * 4]) + 1;

        if (y >= sy && y < sy + height) {
            if (scanline_sprites.size() < 8) {
                scanline_sprites.push_back(i);
            } else {
                sprite_overflow = true;
                break;
            }
        }
    }

    std::vector<uint8_t> sprite_claimed(frame_width, 0);

    for (const int i : scanline_sprites) {
        const int base = i * 4;

        const int sy = static_cast<int>(oam[base]) + 1;
        const int tile = static_cast<int>(oam[base + 1]);
        const int attributes = static_cast<int>(oam[base + 2]);
        const int sx = static_cast<int>(oam[base + 3]);

        const bool flip_h = (attributes & 0x40) != 0;
        const bool flip_v = (attributes & 0x80) != 0;
        const bool behind = (attributes & 0x20) != 0;

        const int palette = attributes & 3;

        int row = y - sy;

        if (flip_v) {
            row = height - 1 - row;
        }

        int table_base;
        int tile_number;

        if (sprites_8x16) {
            table_base = (tile & 1) * 0x1000;
            tile_number = (tile & 0xFE) + row / 8;
            row &= 7;
        } else {
            table_base = (control & 0x08) ? 0x1000 : 0;
            tile_number = tile;
        }

        const int address =
            table_base + tile_number * 16 + row;

        if (address < 0 ||
            address + 8 >= pattern_ram.size()) {
            continue;
        }

        const int low = static_cast<int>(pattern_ram[address]);
        const int high = static_cast<int>(pattern_ram[address + 8]);

        for (int px = 0; px < 8; ++px) {
            const int x = sx + px;

            if (x >= frame_width) {
                break;
            }

            if (x < 8 && !show_left) {
                continue;
            }

            const int bit = flip_h ? px : 7 - px;

            const int pixel =
                ((low >> bit) & 1) |
                (((high >> bit) & 1) << 1);

            if (pixel == 0) {
                continue;
            }

            if (sprite_claimed[x]) {
                continue;
            }

            sprite_claimed[x] = 1;

            const int index = y * frame_width + x;

            const bool bg_opaque =
                (mask & 0x08) != 0 &&
                (x >= 8 || (mask & 0x02) != 0) &&
                background_opaque[index] != 0;

            if (i == 0 &&
                bg_opaque &&
                x < 255 &&
                (mask & 0x18) == 0x18) {
                sprite_zero_hit = true;
            }

            if (behind && bg_opaque) {
                continue;
            }

            const int color_index = read_palette(
                0x3F10 + palette * 4 + pixel
            );

            framebuffer->set_pixel(
                x,
                y,
                nes_color(color_index)
            );
        }
    }

    // Preserve status bits already set by the PPU.
    int current_status = (int)ppu->get("status");

    if (sprite_overflow) {
        current_status |= 0x20;
    }

    if (sprite_zero_hit) {
        current_status |= 0x40;
    }

    ppu->set("status", current_status);
}



void NESRenderer::render_frame() {
    if (framebuffer.is_null() || framebuffer_texture.is_null()) return;
    pattern_ram = ppu->get("pattern_ram");
    nametable_ram = ppu->get("nametable_ram");
    palette_ram = ppu->get("palette_ram");
    mirroring = (int)ppu->get("mirroring");
    four_screen = (bool)ppu->get("four_screen");
    oam = ppu->get("oam");
    control = (int)ppu->get("control");
    mask = (int)ppu->get("mask");
    status = (int)ppu->get("status");
    scroll_x = (int)ppu->get("scroll_x");
    scroll_y = (int)ppu->get("scroll_y");
    scanline_scroll_x = ppu->call("get_scanline_scroll_x");
    scanline_scroll_y = ppu->call("get_scanline_scroll_y");
    scanline_vram_address =
        ppu->call("get_scanline_vram_address");
   
    scanline_fine_x =
        ppu->call("get_scanline_fine_x");
    
    /*for (int i = 0; i < scanline_scroll_x.size(); i += 16) {
        UtilityFunctions::print(
            "Scanline ", i,
            " | X: ", scanline_scroll_x[i],
            " | Y: ", scanline_scroll_y[i]
        );
    }*/
    
    const int sprite_address =
        ((control & 0x08) ? 0x1000 : 0) +
        static_cast<int>(oam[1]) * 16;

    
    render_background();
    render_sprites();
    framebuffer_texture->update(framebuffer);
    set_texture(framebuffer_texture);
}

void NESRenderer::render_background() {
    std::fill(
        background_opaque.begin(),
        background_opaque.end(),
        0
    );

    const bool show_background = (mask & 0x08) != 0;
    const bool show_left = (mask & 0x02) != 0;

    const int universal = read_palette(0x3F00);
    const Color backdrop = nes_color(universal);

    for (int y = 0; y < frame_height; ++y) {
        for (int x = 0; x < frame_width; ++x) {
            const int index = y * frame_width + x;
            Color color = backdrop;

            if (show_background && (x >= 8 || show_left)) {
                int palette_number = 0;
                const int pixel = background_pixel(
                    x, y, palette_number
                );

                if (pixel != 0) {
                    background_opaque[index] = 1;

                    const int color_index = read_palette(
                        0x3F00 + palette_number * 4 + pixel
                    );

                    color = nes_color(color_index);
                }
            }

            framebuffer->set_pixel(x, y, color);
        }
    }
}



void NESRenderer::render_sprites() {
    if (ppu == nullptr || (mask & 0x10) == 0 ||
        oam.size() < 256 || pattern_ram.size() < 0x2000) {
        return;
    }

    const bool show_left = (mask & 0x04) != 0;
    const bool sprites_8x16 = (control & 0x20) != 0;
    const int height = sprites_8x16 ? 16 : 8;

    bool sprite_zero_hit = false;
    bool sprite_overflow = false;

    std::vector<uint8_t> sprite_claimed(
        frame_width * frame_height, 0);

    // Evaluate each scanline independently, preserving OAM order.
    for (int y = 0; y < frame_height; ++y) {
        std::vector<int> scanline_sprites;
        scanline_sprites.reserve(8);

        for (int i = 0; i < 64; ++i) {
            const int sy = static_cast<int>(oam[i * 4]) + 1;

            if (y >= sy && y < sy + height) {
                if (scanline_sprites.size() < 8) {
                    scanline_sprites.push_back(i);
                } else {
                    sprite_overflow = true;
                    break;
                }
            }
        }

        for (const int i : scanline_sprites) {
            const int base = i * 4;
            const int sy = static_cast<int>(oam[base]) + 1;
            const int tile = static_cast<int>(oam[base + 1]);
            const int attributes = static_cast<int>(oam[base + 2]);
            const int sx = static_cast<int>(oam[base + 3]);

            const bool flip_h = (attributes & 0x40) != 0;
            const bool flip_v = (attributes & 0x80) != 0;
            const bool behind = (attributes & 0x20) != 0;
            const int palette = attributes & 3;

            int row = y - sy;

            if (flip_v) {
                row = height - 1 - row;
            }

            int table_base;
            int tile_number;

            if (sprites_8x16) {
                table_base = (tile & 1) * 0x1000;
                tile_number = (tile & 0xFE) + row / 8;
                row &= 7;
            } else {
                table_base = (control & 0x08) ? 0x1000 : 0;
                tile_number = tile;
            }

            const int address =
                table_base + tile_number * 16 + row;

            if (address < 0 || address + 8 >= pattern_ram.size()) {
                continue;
            }

            const int low = static_cast<int>(pattern_ram[address]);
            const int high = static_cast<int>(pattern_ram[address + 8]);

            for (int px = 0; px < 8; ++px) {
                const int x = sx + px;

                if (x >= frame_width) {
                    break;
                }

                if (x < 8 && !show_left) {
                    continue;
                }

                const int bit = flip_h ? px : 7 - px;
                const int pixel =
                    ((low >> bit) & 1) |
                    (((high >> bit) & 1) << 1);

                if (pixel == 0) {
                    continue;
                }

                const int index = y * frame_width + x;

                // Earlier OAM entries own overlapping sprite pixels.
                if (sprite_claimed[index]) {
                    continue;
                }

                sprite_claimed[index] = 1;

                const bool bg_opaque =
                    (mask & 0x08) != 0 &&
                    (x >= 8 || (mask & 0x02) != 0) &&
                    background_opaque[index] != 0;

                // Sprite-zero hit cannot occur at X = 255.
                if (i == 0 && bg_opaque && x < 255 &&
                    (mask & 0x18) == 0x18) {
                    sprite_zero_hit = true;
                }

                if (behind && bg_opaque) {
                    continue;
                }

                const int color_index =
                    read_palette(0x3F10 + palette * 4 + pixel);

                framebuffer->set_pixel(
                    x, y, nes_color(color_index));
            }
        }
    }

    // Preserve VBlank and unrelated status bits.
    int current_status = static_cast<int>(ppu->get("status"));
    current_status &= ~0x60;

    if (sprite_overflow) {
        current_status |= 0x20;
    }

    if (sprite_zero_hit) {
        current_status |= 0x40;
    }

    ppu->set("status", current_status);
}