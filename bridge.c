#include <stddef.h>
#include <ecl/ecl.h>
#include "bridge.h"

#define LISP_STATE_BYTE_SIZE 65
#define LISP_OFF_TO_MOVE     64

static uint8_t gamestateBuffer[GAMESTATE_BYTE_SIZE];
static uint8_t movesBuffer[MAX_MOVES * MOVE_BYTE_SIZE];
static float featuresBuffer[FEATURE_COUNT];

extern void init_gamelogic(cl_object);

/**************************************************************************************************
 Internal utilities  */

/* Invoke a Lisp function accepting no arguments. */
static cl_object call0(const char* name)
  {
    return cl_funcall(1, ecl_make_symbol(name, "CL-USER"));
  }

/* Invoke a Lisp function accepting one integer. */
static cl_object call1(const char* name, int a)
  {
    return cl_funcall(2, ecl_make_symbol(name, "CL-USER"), ecl_make_fixnum(a));
  }

/* Invoke a Lisp function accepting two integers. */
static cl_object call2(const char* name, int a, int b)
  {
    return cl_funcall(3, ecl_make_symbol(name, "CL-USER"), ecl_make_fixnum(a), ecl_make_fixnum(b));
  }

static int valid_index(int index)
  {
    return index >= 0 && index < NUM_SQUARES;
  }

/**************************************************************************************************
 Runtime initialization  */

int main(int argc, char** argv)
  {
    cl_boot(argc, argv);
    ecl_init_module(NULL, init_gamelogic);

    initialize_client();

    return 0;
  }

/**************************************************************************************************
 Buffers  */

uint8_t* gamestate_buffer_client(void)
  {
    return gamestateBuffer;
  }

uint8_t* moves_buffer_client(void)
  {
    return movesBuffer;
  }

float* features_buffer_client(void)
  {
    return featuresBuffer;
  }

/**************************************************************************************************
 State management  */

/* Restore the starting position and export it. */
void initialize_client(void)
  {
    call0("INITIALIZE-CLIENT");
    save_state_client();
  }

/* Unpack 17 external bytes into a 65-element Lisp array.
   Return 1 on successful import, 0 on rejection. */
int load_state_client(void)
  {
    unsigned int i;
    unsigned int shift;
    uint8_t piece;

    cl_object bytes = ecl_alloc_simple_vector(LISP_STATE_BYTE_SIZE, ecl_aet_b8);

    for(i = 0; i < NUM_SQUARES; i++)
      {
        shift = (i & 3) << 1;
        piece = (gamestateBuffer[i >> 2] >> shift) & 3;
        ecl_aset1(bytes, i, ecl_make_fixnum(piece));
      }

    ecl_aset1(bytes, LISP_OFF_TO_MOVE, ecl_make_fixnum(gamestateBuffer[OFF_TO_MOVE]));

    return cl_funcall(2, ecl_make_symbol("LOAD-STATE-CLIENT", "CL-USER"), bytes) != ECL_NIL;
  }

/* Pack the 65-element Lisp array into 17 external bytes. */
void save_state_client(void)
  {
    unsigned int i;
    unsigned int j;
    unsigned int shift;
    uint8_t packed;
    uint8_t piece;

    cl_object bytes = call0("SAVE-STATE-CLIENT");

    for(i = 0; i < OFF_TO_MOVE; i++)
      {
        packed = 0;

        for(j = 0; j < 4; j++)
          {
            piece = (uint8_t)ecl_fixnum(ecl_aref1(bytes, (i << 2) + j));
            shift = j << 1;
            packed |= piece << shift;
          }

        gamestateBuffer[i] = packed;
      }

    gamestateBuffer[OFF_TO_MOVE] = (uint8_t)ecl_fixnum(ecl_aref1(bytes, LISP_OFF_TO_MOVE));
    return;
  }

/**************************************************************************************************
 Turn  */

int now_to_move_client(void)
  {
    return (int)ecl_fixnum(call0("NOW-TO-MOVE-CLIENT"));
  }

/**************************************************************************************************
 Piece identities  */

int is_empty_client(int index)
  {
    return call1("IS-EMPTY-CLIENT", index) != ECL_NIL;
  }

int is_white_client(int index)
  {
    return call1("IS-WHITE-CLIENT", index) != ECL_NIL;
  }

int is_black_client(int index)
  {
    return call1("IS-BLACK-CLIENT", index) != ECL_NIL;
  }

/**************************************************************************************************
 Move generations  */

/* Populate the public move buffer.
   Return the number of moves, NOT the number of bytes.
   Return -1 if the Lisp result violates our buffer contract. */
static int copy_moves(cl_object bytes, int max_moves)
  {
    cl_index i;
    cl_index length = ecl_array_dimension(bytes, 0);

    if(length > (cl_index)(max_moves * MOVE_BYTE_SIZE) || length % MOVE_BYTE_SIZE != 0)
      return -1;

    for(i = 0; i < length; i++)
      movesBuffer[i] = (uint8_t)ecl_fixnum(ecl_aref1(bytes, i));

    return (int)(length / MOVE_BYTE_SIZE);
  }

/* All legal moves available to the side to move. */
int get_moves_client(void)
  {
    return copy_moves(call0("GET-MOVES-CLIENT"), MAX_MOVES);
  }

/* Legal moves available to the selected pawn. */
int get_moves_index_client(int index)
  {
    if(!valid_index(index))
      return 0;

    return copy_moves(call1("GET-MOVES-INDEX-CLIENT", index), MAX_MOVES_INDEX);
  }

/**************************************************************************************************
 Feature interpretation  */

/* Populate the public feature buffer in channel-first order.
   Return the number of floats, NOT the number of bytes.
   Return -1 if the Lisp result violates our buffer contract. */
int interpret_client(void)
  {
    cl_index i;
    cl_object features = call0("INTERPRET-CLIENT");
    cl_index length = ecl_array_dimension(features, 0);

    if(length != FEATURE_COUNT)
      return -1;

    for(i = 0; i < length; i++)
      featuresBuffer[i] = ecl_to_float(ecl_aref1(features, i));

    return (int)length;
  }

/**************************************************************************************************
 Move making  */

/* Trusted executor.
   Check index bounds, but entrust move legality and terminality to the caller. */
int make_move_client(int from, int to)
  {
    if(!valid_index(from) || !valid_index(to) || from == to)
      return 0;

    return call2("MAKE-MOVE-CLIENT", from, to) != ECL_NIL;
  }

/* Validated executor.
   Return 1 upon success, 0 upon rejection. */
int try_move_client(int from, int to)
  {
    return call2("TRY-MOVE-CLIENT", from, to) != ECL_NIL;
  }

/**************************************************************************************************
 Win testing  */

int is_win_client(void)
  {
    return (int)ecl_fixnum(call0("IS-WIN-CLIENT"));
  }

int is_terminal_client(void)
  {
    return call0("IS-TERMINAL-CLIENT") != ECL_NIL;
  }

/**************************************************************************************************
 Display  */

void draw_client(void)
  {
    call0("DRAW-CLIENT");
  }
