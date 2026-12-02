#ifndef BREAKTHROUGH_BRIDGE_H
#define BREAKTHROUGH_BRIDGE_H

#include <stdint.h>

#define GAMESTATE_BYTE_SIZE 17                                      /* Tightly packed encoding. */
#define MOVE_BYTE_SIZE       2                                      /* (From, to). */
#define MAX_MOVES           48                                      /* Safe upper bound. */
#define MAX_MOVES_INDEX      3                                      /* At most three moves per pawn. */
#define NUM_SQUARES         64                                      /* 8 x 8 board. */
#define OFF_TO_MOVE         16                                      /* Offset into the packed bytes of the side to move indicator . */

#define FEATURE_PLANES       8
#define FEATURE_COUNT       (FEATURE_PLANES * NUM_SQUARES)

#ifdef __cplusplus
extern "C"
  {
#endif

uint8_t* gamestate_buffer_client(void);                             //  Buffers.
uint8_t* moves_buffer_client(void);
float* features_buffer_client(void);

void initialize_client(void);                                       //  State management.
int load_state_client(void);
void save_state_client(void);

int now_to_move_client(void);                                       //  Turn.

int is_empty_client(int index);                                     //  Piece identities.
int is_white_client(int index);
int is_black_client(int index);

int get_moves_client(void);                                         //  Move generation.
int get_moves_index_client(int index);

int interpret_client(void);                                         //  Feature interpretation.

int make_move_client(int from, int to);                             //  Move making.
int try_move_client(int from, int to);

int is_win_client(void);                                            //  Win testing.
int is_terminal_client(void);

void draw_client(void);                                             //  Display.

#ifdef __cplusplus
  }
#endif

#endif
