/* pso_board.h - readable core: the board square test and the placement validator.
 *
 * PSO3_Board_IsSquareFree (0x802357C4) / PSO3_Board_IsPassable (0x802595D8) read
 * a square's tile from the board array (row stride 0x10, the tile byte at +4) and
 * accept only type 1; the playable area is the inner rectangle (the outer ring is
 * impassable), matching rules.py square_passable().
 *
 * PSO3_Board_ValidateCardPlacement (0x8023C390), decompile-verified, decides
 * whether a hand card can be set into a slot. The engine state it reads is
 * supplied by the caller (ValidateSet's result, the list membership, the handle's
 * slot index, the record and its type, the occupied slot array and the target
 * square's free flag); this helper does the pure branch logic. Return values are
 * the engine's signed error codes (0 = allowed).
 */
#ifndef PSO_BOARD_H
#define PSO_BOARD_H

/* PSO3_Board_IsValidSquare: the inner rectangle (outer ring impassable). */
static inline int pso_board_is_valid_square(int w, int h, int x, int y) {
    return x >= 1 && y >= 1 && x <= w - 2 && y <= h - 2;
}

/* PSO3_Board_IsSquareFree / IsPassable: a valid square whose tile type is 1.
 * `tiles` is row-major [y*w + x]. */
static inline int pso_board_is_free(const unsigned char* tiles, int w, int h, int x, int y) {
    if (!pso_board_is_valid_square(w, h, x, y)) return 0;
    return tiles[y * w + x] == 1;
}

/* The caller-supplied state PSO3_Board_ValidateCardPlacement reads. */
typedef struct {
    int validate_set_rc;      /* PSO3_Card_ValidateSet result (nonzero returned as-is) */
    int in_list;             /* PSO3_List_FindShort6 succeeded */
    int handle_slot_index;   /* PSO3_CardHandle_GetSlotIndex (must be 2) */
    int has_record;          /* PSO3_Card_GetRecordByIdResolved != 0 */
    int record_type;         /* record+0x44 */
    int set_slot;            /* the requested slot (param_3) */
    const int* slots;        /* 8 entries at board+0x72, -1 = empty */
    int square_free;         /* PSO3_Board_IsSquareFree(x, y) (type 3 only) */
} PsoPlacement;

#define PSO_PLACE_OK        0
#define PSO_PLACE_ERR_LIST  (-0x7F)   /* -127: the card is not in the hand list */
#define PSO_PLACE_ERR_SLOT  (-0x7E)   /* -126: bad/occupied slot */
#define PSO_PLACE_ERR_CARD  (-0x7D)   /* -125: wrong handle/record/type */
#define PSO_PLACE_ERR_SQUARE (-0x7A)  /* -122: the creature's square is not free */

/* PSO3_Board_ValidateCardPlacement (0x8023C390). Returns PSO_PLACE_OK or one of
 * the negative codes above (ValidateSet's own code is passed through). */
static inline int pso_board_validate_placement(const PsoPlacement* p) {
    int slot;
    if (p->validate_set_rc) return p->validate_set_rc;
    if (!p->in_list) return PSO_PLACE_ERR_LIST;
    if (p->handle_slot_index != 2) return PSO_PLACE_ERR_CARD;
    if (!p->has_record) return PSO_PLACE_ERR_CARD;
    if (p->record_type == 4) return PSO_PLACE_ERR_CARD;
    if (p->record_type < 4) {
        if (p->record_type > 1) {              /* type 2 (item) or 3 (creature) */
            slot = p->set_slot - 7;
            if (slot < 0 || slot > 7) return PSO_PLACE_ERR_SLOT;
            if (p->slots[slot] != -1) return PSO_PLACE_ERR_SLOT;
            if (p->record_type == 3 && !p->square_free) return PSO_PLACE_ERR_SQUARE;
            return PSO_PLACE_OK;
        }
        return PSO_PLACE_ERR_CARD;             /* type 0/1 (SC) is not placed this way */
    }
    if (p->record_type < 6) {                  /* type 5: only set_slot 15 */
        if (p->set_slot - 0xF >= 0 && p->set_slot - 0xF < 1) return PSO_PLACE_OK;
        return PSO_PLACE_ERR_SLOT;
    }
    return PSO_PLACE_ERR_CARD;
}

/* PSO3_Board_GetSquareType / SetSquareType: the tile byte at [y*stride + x + 4]
 * (row stride 0x10); here a flat row-major array. */
static inline int pso_board_get_square_type(const unsigned char* tiles, int w, int x, int y) {
    return tiles[y * w + x];
}
static inline void pso_board_set_square_type(unsigned char* tiles, int w, int x, int y, int t) {
    tiles[y * w + x] = (unsigned char)t;
}

/* PSO3_Board_HomeEdgeToStep (0x80272B44): the inward (dx,dy) step for a home edge.
 * 0 -> (+1,0), 1 -> (0,-1), 2 -> (-1,0), anything else -> (0,+1). */
static inline void pso_board_home_edge_to_step(int edge, int* dx, int* dy) {
    if (edge == 0)      { *dx = 1;  *dy = 0; }
    else if (edge == 1) { *dx = 0;  *dy = -1; }
    else if (edge == 2) { *dx = -1; *dy = 0; }
    else                { *dx = 0;  *dy = 1; }
}

/* PSO3_Board_GetPlayerStartPose (0x80272BC0): the home-edge starting square and
 * that edge's extent (dim - 3). edge 0 -> (1,0); 1 -> (0,1); 2 -> (w-2,0);
 * 3 -> (0,h-2). */
static inline void pso_board_player_start_pose(int width, int height, int edge,
                                               int* x, int* y, int* extent) {
    if (edge == 2)      { *x = width - 2;  *y = 0;         *extent = width - 3; }
    else if (edge == 0) { *x = 1;          *y = 0;         *extent = width - 3; }
    else if (edge == 3) { *x = 0;          *y = height - 2; *extent = height - 3; }
    else                { *x = 0;          *y = 1;         *extent = height - 3; }
}

#endif /* PSO_BOARD_H */
