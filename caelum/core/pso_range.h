/* pso_range.h - readable core: the card attack-range templates.
 *
 * A card's range is a 6-row x 5-nibble template stored inline in the definition
 * record at node+0x8C (record+0x70). PSO3_CardDB_NodeRedecode (0x8023D7AC) picks
 * the template by the selector `(record+0x9C >> 8) & 0xF` - 0 leaves the record's
 * own grid, 1..9 copies `pso_range_templates[sel-1]` (that is the 9 x 6-u32 table
 * at DOL 0x8047AF80).
 *
 * PSO3_Board_BuildRangeMask (0x80230D80) expands the template: for each row 0..5
 * and nibble column 0..4, a NON-ZERO nibble sets grid cell (row, col+2) = 1.
 * Special case: when the first template word equals 0x000FFFFF the whole 9x9
 * field is set to 2 instead (the "whole field" pattern).
 *
 * The nine templates (sel 1..9), verified byte-for-byte from 0x8047AF80:
 *   1 single cell | 2 horizontal 3 | 3 vertical 3 | 4 hollow 3x3 | 5 vertical 2
 *   6 whole field | 7 undocumented 9-cell shape | 8 filled 3x3 | 9 empty
 */
#ifndef PSO_RANGE_H
#define PSO_RANGE_H

#include <stdint.h>
#include <string.h>

#define PSO_RANGE_TEMPLATE_COUNT 9u
#define PSO_RANGE_TEMPLATE_ROWS  6u
#define PSO_RANGE_TEMPLATE_COLS  5u
#define PSO_RANGE_GRID           81u      /* 9 x 9 */
#define PSO_RANGE_WHOLE_FIELD    0x000FFFFFu

static const uint32_t pso_range_templates[PSO_RANGE_TEMPLATE_COUNT][PSO_RANGE_TEMPLATE_ROWS] = {
    { 0x00000000u, 0x00000000u, 0x00000000u, 0x00000100u, 0x00000000u, 0x00000000u }, /* 1 */
    { 0x00000000u, 0x00000000u, 0x00000000u, 0x00001110u, 0x00000000u, 0x00000000u }, /* 2 */
    { 0x00000000u, 0x00000100u, 0x00000100u, 0x00000100u, 0x00000000u, 0x00000000u }, /* 3 */
    { 0x00000000u, 0x00000000u, 0x00000000u, 0x00001110u, 0x00001010u, 0x00001110u }, /* 4 */
    { 0x00000000u, 0x00000000u, 0x00000100u, 0x00000100u, 0x00000000u, 0x00000000u }, /* 5 */
    { 0x000FFFFFu, 0x000FFFFFu, 0x000FFFFFu, 0x000FFFFFu, 0x000FFFFFu, 0x000FFFFFu }, /* 6 */
    { 0x00000000u, 0x00000000u, 0x00000100u, 0x00001110u, 0x00001010u, 0x00001110u }, /* 7 */
    { 0x00000000u, 0x00001110u, 0x00001110u, 0x00001110u, 0x00000000u, 0x00000000u }, /* 8 */
    { 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u, 0x00000000u }, /* 9 */
};

/* the raw row word copied into the record by NodeRedecode (0 when sel is 0 or
 * out of range) */
static inline uint32_t pso_range_template_row(unsigned sel, unsigned row) {
    if (sel < 1u || sel > PSO_RANGE_TEMPLATE_COUNT || row >= PSO_RANGE_TEMPLATE_ROWS)
        return 0u;
    return pso_range_templates[sel - 1u][row];
}

/* is template (row, col) set? col is the 5-wide nibble column (0..4). */
static inline int pso_range_template_cell(unsigned sel, unsigned row, unsigned col) {
    if (col >= PSO_RANGE_TEMPLATE_COLS) return 0;
    return ((pso_range_template_row(sel, row) >> (4u * col)) & 0xFu) != 0u;
}

static inline int pso_range_is_whole_field(unsigned sel) {
    return sel >= 1u && sel <= PSO_RANGE_TEMPLATE_COUNT &&
           pso_range_templates[sel - 1u][0] == PSO_RANGE_WHOLE_FIELD;
}

/* Expand a template into an 81-byte 9x9 grid (row-major) exactly as
 * PSO3_Board_BuildRangeMask does, ignoring position/facing. Cells = 1, or all
 * 81 = 2 for the whole-field template. sel 0 leaves the grid zeroed. */
static inline void pso_range_build_mask(unsigned sel, unsigned char out[PSO_RANGE_GRID]) {
    unsigned row, col;
    memset(out, 0, PSO_RANGE_GRID);
    if (sel < 1u || sel > PSO_RANGE_TEMPLATE_COUNT) return;
    if (pso_range_is_whole_field(sel)) {
        memset(out, 2, PSO_RANGE_GRID);
        return;
    }
    for (row = 0; row < PSO_RANGE_TEMPLATE_ROWS; row++) {
        uint32_t w = pso_range_templates[sel - 1u][row];
        for (col = 0; col < PSO_RANGE_TEMPLATE_COLS; col++) {
            if ((w & 0xFu) != 0u)
                out[row * 9u + col + 2u] = 1;
            w >>= 4;
        }
    }
}

#endif /* PSO_RANGE_H */
