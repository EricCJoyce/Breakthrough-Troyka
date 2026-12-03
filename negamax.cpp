/*

sudo docker run --rm -v $(pwd):/src -u $(id -u):$(id -g) --mount type=bind,source=$(pwd),target=/home/src c-wasm em++ -I ./ -Os -s STANDALONE_WASM -s INITIAL_MEMORY=16777216 -s STACK_SIZE=1048576 -s EXPORTED_FUNCTIONS="['_getMaxPly','_getInputBuffer','_getParametersBuffer','_getQueryGameStateBuffer','_getQueryMoveBuffer','_getAnswerGameStateBuffer','_getAnswerMovesBuffer','_getOutputBuffer','_getZobristHashBuffer','_getTranspositionTableBuffer','_getNegamaxSearchBuffer','_getNegamaxMovesBuffer','_getKillerMovesBuffer','_getHistoryTableBuffer','_getStatisticsBuffer','_setSearchId','_getSearchId','_getStatus','_setControlFlag','_unsetControlFlag','_getControlByte','_setTargetDepth','_getTargetDepth','_getDepthAchieved','_resetNodesSearched','_getNodesSearched','_finalDepthAchieved','_finalScore','_getNodeStackSize','_getMovesArenaSize','_initSearch','_incTranspoTableGeneration','_ageHistoryTable','_getTTProbes','_getTTHits','_getTTCutoffs','_getTTDepthQualified','_negamax']" -Wl,--no-entry "negamax.cpp" -o "negamax.wasm"

*/

#include <algorithm>                                                /* For std::max() and std::min(). */
#include <cmath>                                                    /* For std::isfinite(). */
#include <limits>                                                   /* For std::numeric_limits. */

#include "transposition.h"                                          /* Include the Transposition Table library. */
#include "zobrist.h"                                                /* Include the Zobrist hasher, which is an array of unsigned long longs (64-bit ints). */

#define _GAMESTATE_BYTE_SIZE                    17                  /* Number of bytes needed to encode a game state. */
#define _MOVE_BYTE_SIZE                          2                  /* Number of bytes needed to encode a move. */
#define _MAX_MOVES                              48                  /* A safe upper bound on how many moves may be made by a team in a single turn. */
#define _NONE                                   64                  /* Required as a "blank" value without including "gamestate.lsp". */
#define _PLAYER_BYTE_OFFSET                     16                  /* Side to move: 0 = White, 1 = Black. */

#define _EMPTY                                   0                  /* Copied from gamestate.lsp. */
#define _WHITE                                   1                  /* Copied from gamestate.lsp. */
#define _BLACK                                   2                  /* Copied from gamestate.lsp. */

#define _WHITE_TO_MOVE                           0                  /* Copied from gamestate.lsp. */
#define _BLACK_TO_MOVE                           1                  /* Copied from gamestate.lsp. */

#define _MAX_PLY                                 6                  /* Deepest possible depth. */

#define _PARAMETER_ARRAY_SIZE                   12                  /* Number of bytes needed to store search parameters. */

#define _NEGAMAX_NODE_STACK_CAPACITY            32                  /* Maximum simultaneously live DFS nodes. This size should be a power of 2
                                                                       that comfortably upper-bounds (_MAX_PLY + 1). */
#define _NEGAMAX_MOVE_ARENA_CAPACITY          4096                  /* Maximum move records owned by simultaneously live nodes.
                                                                       Should be a power of 2 that safely exceeds
                                                                         (_MAX_PLY + 1) * _MAX_MOVES. */
static_assert(_NEGAMAX_NODE_STACK_CAPACITY >= (_MAX_PLY + 1), "Negamax node stack is too small for configured search depth.");
static_assert(_NEGAMAX_MOVE_ARENA_CAPACITY >= (_MAX_PLY + 1) * _MAX_MOVES, "Negamax move arena is too small for worst-case live move lists.");

#define _NEGAMAX_NODE_BYTE_SIZE                 69                  /* Number of bytes needed to store a negamax node. */
#define _NEGAMAX_MOVE_BYTE_SIZE                  3                  /* Number of bytes needed to store a negamax move. */

#define _KILLER_MOVE_PER_PLY                     2                  /* Typical for other chess engines. */
#define _KILLER_MOVE_MAX_DEPTH                  64                  /* Simply something "comfortably large". */
#define KILLER_NOT_FOUND                         0
#define KILLER_FOUND_FIRST                       1
#define KILLER_FOUND_SECOND                      2

#define PARAM_BUFFER_SEARCHID_OFFSET          0x00                  /* Bytes into "inputParametersBuffer", where the search ID begins. */
#define PARAM_BUFFER_STATUS_OFFSET            0x04                  /* Bytes into "inputParametersBuffer", where the status byte exists. */
#define PARAM_BUFFER_COMMAND_OFFSET           0x05                  /* Bytes into "inputParametersBuffer", where the command byte exists. */
#define PARAM_BUFFER_TARGETDEPTH_OFFSET       0x06                  /* Bytes into "inputParametersBuffer", where the target depth byte exists. */
#define PARAM_BUFFER_DEPTHACHIEVED_OFFSET     0x07                  /* Bytes into "inputParametersBuffer", where the depth achieved byte exists. */
#define PARAM_BUFFER_NODESSEARCHED_OFFSET     0x08                  /* Bytes into "inputParametersBuffer", where the node count begins. */
                                                                    //  Meaning                                            Is root output trustworthy?
                                                                    //  =====================================================================================
#define STATUS_IDLE                           0x00                  /*  No search running. Awaiting instructions.          NO                               */
#define STATUS_RUNNING                        0x01                  /*  Search running. More pulses needed.                Not yet                          */
#define STATUS_DONE                           0x02                  /*  Search completed.                                  YES                              */
#define STATUS_STOP_REQUESTED                 0x03                  /*  Will halt the present search at                    Only previously completed result
                                                                        the next safe point. Clean voluntary stop.                                          */
#define STATUS_STOP_TIME                      0x04                  /*  Will halt the present search at
                                                                        the next safe point. Clean time-budget stop.       Only previously completed result */
#define STATUS_ABORTED                        0x05                  /*  Search was hard-killed.                            Don't trust partial work         */
#define STATUS_ERROR                          0xFF                  /*  An error has occurred.                             NO                               */

#define CTRL_STOP_REQUESTED                   0x01                  /* Set this byte in commandFlags to request that the present search stop. */
#define CTRL_HARD_ABORT                       0x02                  /* Set this byte in commandFlags to request that the present search abort. */
#define CTRL_STOP_TIME                        0x04                  /* Set this byte in commandFlags to indicate that search's time budget expired. */

#define _PHASE_ENTER_NODE                        0                  /* Go to enterNode_step()  when entering negamax(). */
#define _PHASE_GEN_AND_ORDER                     1                  /* Go to expansion_step()  when entering negamax(). */
#define _PHASE_NEXT_MOVE                         2                  /* Go to nextMove_step()   when entering negamax(). */
#define _PHASE_AFTER_CHILD                       3                  /* Go to afterChild_step() when entering negamax(). */
#define _PHASE_FINISH_NODE                       4                  /* Go to finishNode_step() when entering negamax(). */
#define _PHASE_COMPLETE                          5                  /* Write to output buffer when entering negamax() and signal search completion.  */

#define NN_FLAG_TT_CUTOFF                     0x01                  /* Value came directly from the TT; do not store it again. */
#define NN_FLAG_EXACT_EVAL                    0x02                  /* Terminal or static leaf evaluation is exact at this depth. */
#define NN_SET_FLAG(node, f)                 ((node)->flags |= (f))
#define NN_HAS_FLAG(node, f)                 (((node)->flags & (f)) != 0)

#define MOVE_SORTING_TRANSPO_BEST_MOVE_BONUS 10000                  /* Huge bonus to the move already listed as the best one to make. */
#define MOVE_SORTING_KILLER_MOVE_1_BONUS       800                  /* Sizable bonus for being a (fresh) killer move. */
#define MOVE_SORTING_KILLER_MOVE_2_BONUS       700                  /* Slightly diminished bonus for being a (less fresh) killer move. */

#define MOVEFLAG_QUIET                           0                  /* The move is neither a capture nor an advance to the winning rank. */
#define MOVEFLAG_NOISY                           1                  /* The move is a capture or an advance to the winning rank. */

#define _STATS_BUFFER_SIZE                      16                  /* Size of the buffer used to track statistics across pulses. */

#define STATS_TT_PROBES_OFFSET                   0                  /* Offset of the TT probe count. */
#define STATS_TT_HITS_OFFSET                     4                  /* Offset of the TT hit count. */
#define STATS_TT_DEPTH_QUALIFIED_OFFSET          8                  /* Offset of the TT qualified count. */
#define STATS_TT_CUTOFFS_OFFSET                 12                  /* Offset of the TT cutoffs count. */

/**************************************************************************************************
 Typedefs  */

typedef struct NegamaxNodeType                                      //  TOTAL: 69 = _NEGAMAX_NODE_BYTE_SIZE bytes.
  {
    unsigned char gs[_GAMESTATE_BYTE_SIZE];                         //  (17 bytes) The given gamestate as a byte array.
    unsigned int parent;                                            //  (4 bytes) Index into "negamaxSearchBuffer" of this node's parent.
    unsigned char parentMove[_MOVE_BYTE_SIZE];                      //  (2 bytes) Describe the move that led from "parent" to this node.
    unsigned char bestMove[_MOVE_BYTE_SIZE];                        //  (2 bytes) Best move found so far from this node.

    unsigned int moveOffset;                                        //  (4 bytes) Index (inclusive) into a global move buffer where a chunk of child-moves STARTS.
    unsigned int moveCount;                                         //  (4 bytes) How many moves generated for this node.
    unsigned int moveNextPtr;                                       //  (4 bytes) The index of the MOVE TO TRY NEXT.

    signed char depth;                                              //  (1 byte) Counts down to 0.
    unsigned char ply;                                              //  (1 byte) Distance from root (starts at 0).

    float originalAlpha;                                            //  (4 bytes) The alpha value saved at the top of the negamax call.
    float alpha;                                                    //  (4 bytes) Lower bound.
    float beta;                                                     //  (4 bytes) Upper bound.
    float value;                                                    //  (4 bytes) Value computed over this node's children and/or eventually returned.

    unsigned long long zhash;                                       //  (8 bytes) Zobrist hash of the given gamestate byte array.
    unsigned int hIndex;                                            //  (4 bytes) Zobrist hash modulo table length, adjusted as necessary using linear probing.

    unsigned char phase;                                            //  (1 byte) In {_PHASE_ENTER_NODE, _PHASE_GEN_AND_ORDER, _PHASE_NEXT_MOVE,
                                                                    //               _PHASE_AFTER_CHILD, _PHASE_FINISH_NODE}.
    unsigned char flags;                                            //  (1 byte) TT cutoff / exact evaluation flags.
  } NegamaxNode;

typedef struct NegamaxMoveType                                      //  TOTAL: 3 = _NEGAMAX_MOVE_BYTE_SIZE bytes.
  {
    unsigned char moveByteArray[_MOVE_BYTE_SIZE];                   //  (2 bytes) Enough bytes to encode a move.
    unsigned char quietMove;                                        //  (1 byte)  0 = quiet; 1 = noisy.
  } NegamaxMove;

/**************************************************************************************************
 Prototypes  */

 /*  Imported from the Player object's evaluationEngine module.
     This gives you linguistic independence: leave tree-search to C++. */
                                                                    //  Bridge between WebAssembly Modules:
                                                                    //  Prepare to query the Evaluation Engine by copying the Negamax Engine's
                                                                    //  query-gamestate-buffer contents into the Evaluation Engine's input-gamestate buffer.
__attribute__((import_module("env"), import_name("_copyQuery2EvalGSInput"))) void copyQuery2EvalGSInput();
                                                                    //  Bridge between WebAssembly Modules:
                                                                    //  Prepare to query the Evaluation Engine by copying the Negamax Engine's
                                                                    //  query-move-buffer contents into the Evaluation Engine's input-move buffer.
__attribute__((import_module("env"), import_name("_copyQuery2EvalMoveInput"))) void copyQuery2EvalMoveInput();
                                                                    //  Bridge between WebAssembly Modules:
                                                                    //  Copy the Evaluation Engine's output-gamestate
                                                                    //  to the Negamax Engine's answer-gamestate buffer.
__attribute__((import_module("env"), import_name("_copyEvalOutput2AnswerGSBuffer"))) void copyEvalOutput2AnswerGSBuffer();
                                                                    //  Bridge between WebAssembly Modules:
                                                                    //  Copy the Evaluation Engine's output-moves
                                                                    //  to the Negamax Engine's answer-moves buffer.
                                                                    //  (That is, copy the given number n of byte-chunks to the answer-moves buffer.)
__attribute__((import_module("env"), import_name("_copyEvalOutput2AnswerMovesBuffer"))) void copyEvalOutput2AnswerMovesBuffer(unsigned int);
                                                                    //  Bridge between WebAssembly Modules:
                                                                    //  Query the Evaluation Engine.
                                                                    //  Is the GameState encoded in Evaluation Engine's input buffer terminal?
__attribute__((import_module("env"), import_name("_isTerminal"))) bool isTerminal();
                                                                    //  Bridge between WebAssembly Modules:
                                                                    //  Query the Evaluation Engine.
                                                                    //  Make Evaluation Engine write the child-state bytes resulting from the given move
                                                                    //  to the Evaluation Engine's output buffer.
__attribute__((import_module("env"), import_name("_makeMove"))) void makeMove();
                                                                    //  Bridge between WebAssembly Modules:
                                                                    //  Query the Evaluation Engine.
                                                                    //  Evaluate the loaded game state (exact if terminal).
__attribute__((import_module("env"), import_name("_evaluate"))) float evaluate();
                                                                    //  Bridge between WebAssembly Modules:
                                                                    //  Query the Evaluation Engine.
                                                                    //  Generate and cache unsorted scored legal moves; return their count.
__attribute__((import_module("env"), import_name("_getMoves"))) unsigned int getMoves();

extern "C"
  {
    unsigned char getMaxPly(void);

    unsigned char* getInputBuffer(void);
    unsigned char* getParametersBuffer(void);
    unsigned char* getOutputBuffer(void);
    unsigned char* getQueryGameStateBuffer(void);
    unsigned char* getQueryMoveBuffer(void);
    unsigned char* getAnswerGameStateBuffer(void);
    unsigned char* getAnswerMovesBuffer(void);
    unsigned char* getZobristHashBuffer(void);
    unsigned char* getTranspositionTableBuffer(void);
    unsigned char* getNegamaxSearchBuffer(void);
    unsigned char* getNegamaxMovesBuffer(void);
    unsigned char* getKillerMovesBuffer(void);
    unsigned char* getHistoryTableBuffer(void);
    unsigned char* getStatisticsBuffer(void);

    void setSearchId(unsigned int);
    unsigned int getSearchId(void);
    unsigned char getStatus(void);
    void setControlFlag(unsigned char);
    void unsetControlFlag(unsigned char);
    unsigned char getControlByte(void);
    void setTargetDepth(unsigned char);
    unsigned char getTargetDepth(void);
    unsigned char getDepthAchieved(void);
    void resetNodesSearched(void);
    unsigned int getNodesSearched(void);
    unsigned char finalDepthAchieved(void);
    float finalScore(void);
    unsigned int getNodeStackSize(void);
    unsigned int getMovesArenaSize(void);

    void initSearch(void);
    void incTranspoTableGeneration(void);
    void ageHistoryTable(void);
    unsigned int getTTProbes(void);
    unsigned int getTTHits(void);
    unsigned int getTTCutoffs(void);
    unsigned int getTTDepthQualified(void);
    bool negamax(void);
  }

void enterNode_step(unsigned int, NegamaxNode*);
void transpoProbe(unsigned int, NegamaxNode*);
unsigned int findTranspoSlot(unsigned long long, TranspoRecord*, bool*);
void expansion_step(unsigned int, NegamaxNode*);
void nextMove_step(unsigned int, NegamaxNode*);
void afterChild_step(unsigned int, NegamaxNode*);
void finishNode_step(unsigned int, NegamaxNode*);

void quicksort(bool, signed int*, NegamaxMove*, unsigned int, unsigned int);
unsigned int partition(bool, signed int*, NegamaxMove*, unsigned int, unsigned int);

unsigned int restoreNegamaxSearchBufferLength(void);
unsigned int restoreNegamaxMoveBufferLength(void);
void saveNegamaxSearchBufferLength(unsigned int);
void saveNegamaxMoveBufferLength(unsigned int);
void restoreNode(unsigned int, NegamaxNode* );
void saveNode(NegamaxNode*, unsigned int);
void restoreMove(unsigned int, NegamaxMove*);
void saveMove(NegamaxMove*, unsigned int);

unsigned long long hash(unsigned char*);

unsigned char killerLookup(unsigned char, unsigned char, unsigned char);
void killerAdd(unsigned char, unsigned char, unsigned char);

signed int historyLookup(unsigned char, unsigned char, unsigned char);
void historyUpdate(unsigned char, unsigned char, unsigned char, unsigned char);

void incrementNodeCtr(void);
unsigned int generationAge(unsigned char, unsigned char);
unsigned int statsGet(unsigned int);
void statsSet(unsigned int, unsigned int);
void statsIncrement(unsigned int);
void resetTTStats(void);

/**************************************************************************************************
 Globals  */
                                                                    //  17 bytes.
                                                                    //  Global array containing the serialized game state:
unsigned char inputGameStateBuffer[_GAMESTATE_BYTE_SIZE];           //  Input from Player.js to its negamaxEngine.

                                                                    //  12 bytes.
                                                                    //  Search ID:      4 bytes.
                                                                    //  Status:         1 byte.
                                                                    //  Control Flags:  1 byte.
                                                                    //  Target Depth:   1 byte.
                                                                    //  Depth Reached:  1 byte.
unsigned char inputParametersBuffer[_PARAMETER_ARRAY_SIZE];         //  Nodes Searched: 4 bytes.

                                                                    //  24 bytes.
                                                                    //  Global array containing: {serialized game state (sanity check),
                                                                    //                            1-byte uchar          (depth achieved),
                                                                    //                            serialized move       (move to make in this state),
                                                                    //                            4-byte float          (score)                      }
                                                                    //  Output from negamaxEngine to Player.js.
unsigned char outputBuffer[_GAMESTATE_BYTE_SIZE + 1 + _MOVE_BYTE_SIZE + 4];

                                                                    //  17 bytes.
                                                                    //  Global array containing the serialized (query) game state:
unsigned char queryGameStateBuffer[_GAMESTATE_BYTE_SIZE];           //  Input from negamaxEngine to evaluationEngine.

                                                                    //  2 bytes.
                                                                    //  Global array containing the serialized (query) move:
unsigned char queryMoveBuffer[_MOVE_BYTE_SIZE];                     //  Input from negamaxEngine to evaluationEngine.

                                                                    //  17 bytes.
                                                                    //  Global array containing a serialized (answer) game state:
unsigned char answerGameStateBuffer[_GAMESTATE_BYTE_SIZE];          //  Output from evaluationEngine to negamaxEngine.

                                                                    //  336 bytes.
                                                                    //  Global array containing: {serialized (answer-move, rough score, quiet-flag)}:
                                                                    //  Output from evaluationEngine to negamaxEngine.
unsigned char answerMovesBuffer[_MAX_MOVES * (_MOVE_BYTE_SIZE + 5)];//  The actual number of moves is the unsigned char returned by this function.

                                                                    //  1,032 bytes.
unsigned char zobristHashBuffer[ZHASH_TABLE_SIZE * 8];              //  Global array containing the serialized Zobrist-hasher values (unsigned long longs).
                                                                    //  "Keys" are simply unsigned int values #defined above.

                                                                    //  8,912,897 bytes.
                                                                    //  For "transpositionTableBuffer" included in "transposition.h".

                                                                    //  2,212 bytes.
                                                                    //  Flat, global array that behaves like a DFS stack for negamax nodes.
                                                                    //  First four bytes are for an unsigned int: the length of the array.
unsigned char negamaxSearchBuffer[4 + _NEGAMAX_NODE_STACK_CAPACITY * _NEGAMAX_NODE_BYTE_SIZE];

                                                                    //  12,292 bytes.
                                                                    //  Flat, global array that accumulates all moves for all nodes.
                                                                    //  First four bytes are for an unsigned int: the length of the array.
unsigned char negamaxMovesBuffer[4 + _NEGAMAX_MOVE_ARENA_CAPACITY * _NEGAMAX_MOVE_BYTE_SIZE];

                                                                    //  256 bytes.
                                                                    //  Each entry is [from_1, to_1, from_2, to_2].
                                                                    //  Each square is encoded as index + 1; zero marks an unused slot.
                                                                    //  (By definition, killer moves are "quiet"--neither captures nor winning-rank advances.)
                                                                    //  This buffer is arranged as:
                                                                    //  [ (ply-0 from, ply-0 to)         (ply-0 from, ply-0 to),
                                                                    //    (ply-1 from, ply-1 to)         (ply-1 from, ply-1 to),
                                                                    //    (ply-2 from, ply-2 to)         (ply-2 from, ply-2 to),
                                                                    //                               . . .
                                                                    //    (ply-MAX-1 from, ply-MAX-1 to) (ply-MAX-1 from, ply-MAX-1 to)  ]
unsigned char killerMovesTableBuffer[_KILLER_MOVE_PER_PLY * _KILLER_MOVE_MAX_DEPTH * _MOVE_BYTE_SIZE];


unsigned char historyTableBuffer[2 * _NONE * _NONE];                //  8,192 bytes.

static unsigned char killerRoot[_GAMESTATE_BYTE_SIZE];              //  Clear killers for a new root, not for iterative deepening.
static bool killerRootValid = false;

                                                                    //  16 bytes.
                                                                    //  TT probe count:      4 bytes
                                                                    //  TT hits count:       4 bytes
                                                                    //  TT qualified count:  4 bytes
unsigned char statsBuffer[_STATS_BUFFER_SIZE];                      //  TT cutoffs count:    4 bytes

                                                                    //  ===================================================================
                                                                    //  SUBTOTAL:  8,937,322 bytes.

                                                                    //  Give the stack 1,048,576 bytes.

                                                                    //  TOTAL:     9,985,898 bytes.
                                                                    //  Round to:  10,027,008 = 153 pages (cover units of 65,536).

                                                                    //  Compile:   16,777,216 = 256 pages (cover units of 65,536).

/**************************************************************************************************
 Maximum ply.  */

unsigned char getMaxPly(void)
  {
    return _MAX_PLY;
  }

/**************************************************************************************************
 Pointer-retrieval functions  */

/* Expose the global array declared here to JavaScript.
   Player.js writes bytes arrays here and then calls its "negamaxEngine". */
unsigned char* getInputBuffer(void)
  {
    return &inputGameStateBuffer[0];
  }

/* Expose the global array declared here to JavaScript.
   Player.js reads and writes byte arrays here. */
unsigned char* getParametersBuffer(void)
  {
    return &inputParametersBuffer[0];
  }

/* Expose the global array declared here to JavaScript.
   "negamaxEngine" writes its output here for Player.js to pick up: {gamestate as byte array, depth byte, move as byte array, float32 score}.
   This stands for {root state, depth searched, best move, float score}. */
unsigned char* getOutputBuffer(void)
  {
    return &outputBuffer[0];
  }

/* Expose the global array declared here to JavaScript (just so we can address it).
   Player's "negamaxEngine" writes a game states as a byte array here and then calls Player.js's "evaluationEngine". */
unsigned char* getQueryGameStateBuffer(void)
  {
    return &queryGameStateBuffer[0];
  }

/* Expose the global array declared here to JavaScript (just so we can address it).
   Player's "negamaxEngine" writes a move as a byte array here and then calls Player.js's "evaluationEngine". */
unsigned char* getQueryMoveBuffer(void)
  {
    return &queryMoveBuffer[0];
  }

/* Expose the global array decalred here to JavaScript (just so we can address it). */
unsigned char* getAnswerGameStateBuffer(void)
  {
    return &answerGameStateBuffer[0];
  }

/* Expose the global array decalred here to JavaScript (just so we can address it). */
unsigned char* getAnswerMovesBuffer(void)
  {
    return &answerMovesBuffer[0];
  }

/* Expose the global array declared here to JavaScript (just so we can fill it).
   Filled once and read-only throughout a match. */
unsigned char* getZobristHashBuffer(void)
  {
    return &zobristHashBuffer[0];                                   //  Serialized keys are initialized by JavaScript.
  }

/* Expose the global array declared in "transposition.h" to JavaScript (just so we can address it). */
unsigned char* getTranspositionTableBuffer(void)
  {
    return &transpositionTableBuffer[0];
  }

/* Expose the global array decalred here to JavaScript (just so we can address it). */
unsigned char* getNegamaxSearchBuffer(void)
  {
    return &negamaxSearchBuffer[0];
  }

/* Expose the global array decalred here to JavaScript (just so we can address it). */
unsigned char* getNegamaxMovesBuffer(void)
  {
    return &negamaxMovesBuffer[0];
  }

/* Expose the global array decalred here to JavaScript (just so we can address it). */
unsigned char* getKillerMovesBuffer(void)
  {
    return &killerMovesTableBuffer[0];
  }

/* Expose the global array decalred here to JavaScript (just so we can address it). */
unsigned char* getHistoryTableBuffer(void)
  {
    return &historyTableBuffer[0];
  }

/* Expose the global array decalred here to JavaScript (just so we can address it). */
unsigned char* getStatisticsBuffer(void)
  {
    return &statsBuffer[0];
  }

/**************************************************************************************************
 Search parameter functions  */

/* Set the search ID. */
void setSearchId(unsigned int searchId)
  {
    unsigned char buffer4[4];
    unsigned char i;

    memcpy(buffer4, (unsigned char*)(&searchId), 4);                //  Force the unsigned int into a 4-byte temp buffer.
    for(i = 0; i < 4; i++)                                          //  Copy bytes to parameters buffer.
      inputParametersBuffer[PARAM_BUFFER_SEARCHID_OFFSET + i] = buffer4[i];

    return;
  }

/* Retrieve the search ID from the parameters buffer. */
unsigned int getSearchId(void)
  {
    unsigned int searchId;
    unsigned char buffer4[4];
    unsigned char i;

    for(i = 0; i < 4; i++)
      buffer4[i] = inputParametersBuffer[PARAM_BUFFER_SEARCHID_OFFSET + i];

    memcpy(&searchId, buffer4, 4);                                  //  Force the 4-byte buffer into an unsigned int.

    return searchId;
  }

/* Retrieve the search status from the parameters buffer. */
unsigned char getStatus(void)
  {
    return inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET];
  }

/* Set a bit (or bits) in the command byte. */
void setControlFlag(unsigned char flag)
  {
    inputParametersBuffer[PARAM_BUFFER_COMMAND_OFFSET] |= flag;
    return;
  }

/* Unset a bit (or bits) in the command byte. */
void unsetControlFlag(unsigned char flag)
  {
    inputParametersBuffer[PARAM_BUFFER_COMMAND_OFFSET] &= ~(flag);
    return;
  }

/* Retrieve the command byte. */
unsigned char getControlByte(void)
  {
    return inputParametersBuffer[PARAM_BUFFER_COMMAND_OFFSET];
  }

/* Set the target depth. */
void setTargetDepth(unsigned char depth)
  {
    inputParametersBuffer[PARAM_BUFFER_TARGETDEPTH_OFFSET] = depth;
    return;
  }

/* Retrieve the target depth. */
unsigned char getTargetDepth(void)
  {
    return inputParametersBuffer[PARAM_BUFFER_TARGETDEPTH_OFFSET];
  }

/* Retrieve the depth achieved by search (so far). */
unsigned char getDepthAchieved(void)
  {
    return inputParametersBuffer[PARAM_BUFFER_DEPTHACHIEVED_OFFSET];
  }

/* Reset the number of nodes searched to zero. */
void resetNodesSearched(void)
  {
    unsigned int ctr;
    unsigned char buffer4[4];
    unsigned char i;

    ctr = 0;

    memcpy(buffer4, (unsigned char*)(&ctr), 4);                     //  Force the unsigned int into a 4-byte temp buffer.
    for(i = 0; i < 4; i++)                                          //  Copy bytes to parameters buffer.
      inputParametersBuffer[PARAM_BUFFER_NODESSEARCHED_OFFSET + i] = buffer4[i];

    return;
  }

/* Retrieve the number of nodes searched. */
unsigned int getNodesSearched(void)
  {
    unsigned int ctr;
    unsigned char buffer4[4];
    unsigned char i;

    for(i = 0; i < 4; i++)
      buffer4[i] = inputParametersBuffer[PARAM_BUFFER_NODESSEARCHED_OFFSET + i];

    memcpy(&ctr, buffer4, 4);                                       //  Force the 4-byte buffer into an unsigned int.

    return ctr;
  }

/* Read the depth achieved from "outputBuffer" and return it as a value. */
unsigned char finalDepthAchieved(void)
  {
    return outputBuffer[_GAMESTATE_BYTE_SIZE];
  }

/* Read the score from "outputBuffer" and return it as a value. */
float finalScore(void)
  {
    float score;
    unsigned char buffer4[4];
    unsigned char i;

    for(i = 0; i < 4; i++)
      buffer4[i] = outputBuffer[_GAMESTATE_BYTE_SIZE + 1 + _MOVE_BYTE_SIZE + i];

    memcpy(&score, buffer4, 4);                                     //  Force the 4-byte buffer into a float.

    return score;
  }

/* (Diagnostic) */
unsigned int getNodeStackSize(void)
  {
    return restoreNegamaxSearchBufferLength();
  }

/* (Diagnostic) */
unsigned int getMovesArenaSize(void)
  {
    return restoreNegamaxMoveBufferLength();
  }

/**************************************************************************************************
 Negamax-search functions  */

/* Initialize the root node for (interruptible) negamax search. */
void initSearch(void)
  {
    NegamaxNode root;
    unsigned char depth;
    unsigned int i;
                                                                    //  Set status to RUNNING.
    inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET] = STATUS_RUNNING;

    resetTTStats();                                                 //  Reset transposition-table statistics.

    if(getGeneration() == 0)                                        //  Generation zero denotes an unused TT record.
      incGeneration();

    if(!killerRootValid || memcmp(killerRoot, inputGameStateBuffer, _GAMESTATE_BYTE_SIZE) != 0)
      {
        memset(killerMovesTableBuffer, 0, sizeof(killerMovesTableBuffer));
        memcpy(killerRoot, inputGameStateBuffer, _GAMESTATE_BYTE_SIZE);
        killerRootValid = true;
      }

    for(i = 0; i < _GAMESTATE_BYTE_SIZE; i++)                       //  Copy root gamestate byte array from global "inputGameStateBuffer"
      root.gs[i] = inputGameStateBuffer[i];                         //  to negamax root node.

    root.parent = 0;                                                //  Set root's parent index to...

    root.parentMove[0] = _NONE;                                     //  Set the root's parent-move to a blank-move.
    root.parentMove[1] = _NONE;

    root.bestMove[0] = _NONE;                                       //  Set the root's best-move to a blank-move.
    root.bestMove[1] = _NONE;

    root.moveOffset = 0;                                            //  Set offset into moves buffer for the children of root.
    root.moveCount = 0;                                             //  Set the number of children root has.
    root.moveNextPtr = 0;                                           //  Set the index to which root's children iterator currently points.

    depth = inputParametersBuffer[PARAM_BUFFER_TARGETDEPTH_OFFSET]; //  Retrieve target-depth parameter, clamp minimum to 1, clamp maximum to _MAX_PLY.
    if(depth < 1)
      depth = 1;
    else if(depth > _MAX_PLY)
      depth = _MAX_PLY;
    inputParametersBuffer[PARAM_BUFFER_TARGETDEPTH_OFFSET] = depth;

    root.depth = (signed char)depth;                                //  Set root's depth to "depth".
    root.ply = 0;                                                   //  Set root's ply to zero.

    root.originalAlpha = -std::numeric_limits<float>::infinity();   //  Initialize root's originalAlpha.
    root.alpha = -std::numeric_limits<float>::infinity();           //  Initialize root's alpha.
    root.beta = std::numeric_limits<float>::infinity();             //  Initialize root's beta.
    root.value = -std::numeric_limits<float>::infinity();           //  Initialize root's value.

    root.zhash = 0L;                                                //  Initialize root's zhash.
    root.hIndex = 0;                                                //  Initialize root's hIndex.

    root.phase = _PHASE_ENTER_NODE;                                 //  Indicate that no work has been done on this node yet:
                                                                    //  the first thing to try is a transposition table lookup.
    root.flags = 0;

    saveNegamaxSearchBufferLength(1);                               //  Write number of NegamaxNodes in "negamaxSearchBuffer".
    saveNegamaxMoveBufferLength(0);                                 //  Blank out the move buffer.
    saveNode(&root, 0);                                             //  Write serialized node to head of "negamaxSearchBuffer".

    return;
  }

/* HEARTBEAT NEGAMAX

   Depth-first search for a two-player, perfect-information, zero-sum game.
   Uses alpha-beta pruning and a transposition table.

   So that tree search does not overwhelm the client-side CPU, negamax must be redesigned in a "heartbeat" manner. */
bool negamax(void)
  {
    unsigned char status;
    unsigned int stackLength;

    unsigned int gsIndex;
    NegamaxNode node;
                                                                    //  Retrieve control flags.
    unsigned char controlFlags = inputParametersBuffer[PARAM_BUFFER_COMMAND_OFFSET];

    unsigned char buffer4[4];
    unsigned int i, j;

    status = getStatus();
    if(status != STATUS_RUNNING)
      return true;

    //////////////////////////////////////////////////////////////////  Is search halting?
    if(controlFlags & CTRL_HARD_ABORT)                              //  Bail out immediately.
      {
                                                                    //  Set status to aborted.
        inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET] = STATUS_ABORTED;
        return true;
      }

    //////////////////////////////////////////////////////////////////  Is search halting because of the time budget?
    if(controlFlags & CTRL_STOP_TIME)
      {
        inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET] = STATUS_STOP_TIME;
        return true;
      }

    //////////////////////////////////////////////////////////////////  Search was stopped deliberately at a heartbeat boundary.
    if(controlFlags & CTRL_STOP_REQUESTED)                          //  Internal buffers are structurally sound, but this particular search
      {                                                             //  did not necessarily produce a completed root result.
        inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET] = STATUS_STOP_REQUESTED;
        return true;
      }

    //////////////////////////////////////////////////////////////////  Proceed.
    stackLength = restoreNegamaxSearchBufferLength();
                                                                    //  Stack guard.
    if(stackLength == 0 || stackLength > _NEGAMAX_NODE_STACK_CAPACITY)
      {
        inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET] = STATUS_ERROR;
        return true;
      }

    gsIndex = stackLength - 1;                                      //  Index for top of stack is length minus one.
    restoreNode(gsIndex, &node);                                    //  Restore the node at the top of the stack.

    switch(node.phase)
      {
        //////////////////////////////////////////////////////////////  First operations with a node.
        case _PHASE_ENTER_NODE:                                     //  - Compute the hash for this node.
                                                                    //  - Test whether the given game state is terminal.
                                                                    //  - Probe the transposition table for a cutoff or ordering hint.
          enterNode_step(gsIndex, &node);
          break;

        //////////////////////////////////////////////////////////////  Generate moves/children.
        case _PHASE_GEN_AND_ORDER:                                  //  - Get moves for the given game state (scored fast-n-cheap by Evaluation Module).
                                                                    //  - Update those scores using information from the Negamax Module.
                                                                    //  - Sort moves by these scores.
                                                                    //  - Append sorted (best-first) moves to "negamaxMoveBuffer".
          expansion_step(gsIndex, &node);
          break;

        //////////////////////////////////////////////////////////////  Whichever child-move is next to try for the top node,
                                                                    //  apply it to the game state and make a new node out of it.
        case _PHASE_NEXT_MOVE:                                      //  - Check whether all moves of the given node have been searched already.
                                                                    //  - If not, apply the next move to the node's game state, get a new game state.
                                                                    //  - Make a new node out of this new game state and push it to the node stack.
          nextMove_step(gsIndex, &node);
          break;

        //////////////////////////////////////////////////////////////  Incorporate the node's data into its parent.
        case _PHASE_AFTER_CHILD:                                    //  - Update the node's parent's value.
                                                                    //  - Test for cutoffs.
                                                                    //  - Update killers and history heuristic.
          afterChild_step(gsIndex, &node);
          break;

        //////////////////////////////////////////////////////////////  Write to the Transpo Table.
        case _PHASE_FINISH_NODE:
          finishNode_step(gsIndex, &node);
          break;

        //////////////////////////////////////////////////////////////  Write to outputBuffer and signal search completion.
        case _PHASE_COMPLETE:
          i = 0;
          for(j = 0; j < _GAMESTATE_BYTE_SIZE; j++)                 //  Copy game state to output buffer.
            outputBuffer[i++] = node.gs[j];
                                                                    //  When the root completes, the depth achieved equals the depth requested.
          inputParametersBuffer[PARAM_BUFFER_DEPTHACHIEVED_OFFSET] = (unsigned char)node.depth;
                                                                    //  Copy depth to output buffer.
          outputBuffer[i++] = inputParametersBuffer[PARAM_BUFFER_DEPTHACHIEVED_OFFSET];

          for(j = 0; j < _MOVE_BYTE_SIZE; j++)                      //  Copy best move for this state, as determined by depth, to output buffer.
            outputBuffer[i++] = node.bestMove[j];

          memcpy(buffer4, (unsigned char*)(&node.value), 4);        //  Force the float into a 4-byte temp buffer.
          for(j = 0; j < 4; j++)                                    //  Copy bytes to output buffer.
            outputBuffer[i++] = buffer4[j];

                                                                    //  Indicate that search is DONE.
          inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET] = STATUS_DONE;

          break;

        //////////////////////////////////////////////////////////////  Unknown phases are errors.
        default:
          inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET] = STATUS_ERROR;

          break;
      }

    status = inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET];
                                                                    //  True: search is complete (or crashed or halted); False: search is ongoing.
    return (status == STATUS_DONE           ||
            status == STATUS_STOP_REQUESTED ||
            status == STATUS_STOP_TIME      ||
            status == STATUS_ABORTED        ||
            status == STATUS_ERROR          );
  }

/* HEARTBEAT NEGAMAX: _PHASE_ENTER_NODE
   Check terminal status, probe the TT, and evaluate at the fixed-depth horizon. */
void enterNode_step(unsigned int gsIndex, NegamaxNode* node)
  {
    bool terminal;
    unsigned int i;
                                                                    //  Validate the packed representation before indexing Zobrist keys.
    if(node->gs[_PLAYER_BYTE_OFFSET] > _BLACK_TO_MOVE)              //  Game legality remains the responsibility of the Lisp module.
      {
        inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET] = STATUS_ERROR;
        return;
      }
    for(i = 0; i < _PLAYER_BYTE_OFFSET; i++)
      {
        unsigned char b = node->gs[i];
        if(b & (b >> 1) & 0x55)
          {
            inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET] = STATUS_ERROR;
            return;
          }
      }

    node->zhash = hash(node->gs);
    node->hIndex = hashIndex(node->zhash);
    memcpy(queryGameStateBuffer, node->gs, _GAMESTATE_BYTE_SIZE);
    copyQuery2EvalGSInput();

    terminal = isTerminal();
    if(!terminal)
      {
        transpoProbe(gsIndex, node);
        if(node->phase == _PHASE_FINISH_NODE)
          return;
      }

    if(terminal || node->depth <= 0)
      {
        node->value = evaluate();                                   //  Evaluation is always relative to the side to move in node->gs.
        if(!std::isfinite(node->value) || (terminal && node->value != 1.0f && node->value != -1.0f))
          {
            inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET] = STATUS_ERROR;
            return;
          }
        if(!terminal)
          node->value = std::max(-0.999999f, std::min(0.999999f, node->value));

        node->bestMove[0] = _NONE;
        node->bestMove[1] = _NONE;
        NN_SET_FLAG(node, NN_FLAG_EXACT_EVAL);
        node->phase = _PHASE_FINISH_NODE;
        incrementNodeCtr();
        saveNode(node, gsIndex);
        return;
      }

    node->phase = _PHASE_GEN_AND_ORDER;
    saveNode(node, gsIndex);
    return;
  }

/* Locate a matching lock, or select a replacement slot. Never erase a probe chain.
   Reuse the same lookup when storing: a descendant may have occupied our old slot.
   The probe budget bounds the work done in one heartbeat even when the TT fills. */
unsigned int findTranspoSlot(unsigned long long lock, TranspoRecord* record, bool* found)
  {
    unsigned int home = hashIndex(lock);
    unsigned int index = home;
    unsigned int stale = _TRANSPO_TABLE_SIZE;
    unsigned int i;
    unsigned char generation = getGeneration();

    *found = false;
    for(i = 0; i < _TRANSPO_PROBE_LIMIT; i++)
      {
        if(!fetchRecord(index, record))
          return (stale < _TRANSPO_TABLE_SIZE) ? stale : index;

        if(record->lock == lock)
          {
            *found = true;
            return index;
          }

        if(stale == _TRANSPO_TABLE_SIZE && generationAge(generation, record->age) >= _TRANSPO_AGE_THRESHOLD)
          stale = index;

        index = (index + 1) % _TRANSPO_TABLE_SIZE;
      }

    return (stale < _TRANSPO_TABLE_SIZE) ? stale : home;
  }

/* Use a stored move for ordering at any depth.
   Use a stored score only at the requested depth, preserving strict fixed-depth minimax semantics.
   Bounds may cut off, but never narrow the original search window. */
void transpoProbe(unsigned int gsIndex, NegamaxNode* node)
  {
    TranspoRecord record;
    bool found, validMove;

    statsIncrement(STATS_TT_PROBES_OFFSET);
    node->hIndex = findTranspoSlot(node->zhash, &record, &found);
    if(!found)
      return;

    statsIncrement(STATS_TT_HITS_OFFSET);
    record.age = getGeneration();
    serializeTranspoRecord(&record, transpositionTableBuffer + 1 + node->hIndex * _TRANSPO_RECORD_BYTE_SIZE);

    validMove = (record.bestMove[0] < _NONE && record.bestMove[1] < _NONE);
    if(validMove && node->depth > 0)
      memcpy(node->bestMove, record.bestMove, _MOVE_BYTE_SIZE);

    if(record.depth != node->depth)
      return;

    statsIncrement(STATS_TT_DEPTH_QUALIFIED_OFFSET);
                                                                    //  A nonterminal root must return a real move, not a bound without one.
    if(node->parent == gsIndex && (record.type != NODE_TYPE_PV || !validMove))
      return;

    if(record.type == NODE_TYPE_PV ||
       (record.type == NODE_TYPE_CUT && record.score >= node->beta) ||
       (record.type == NODE_TYPE_ALL && record.score <= node->alpha))
      {
        statsIncrement(STATS_TT_CUTOFFS_OFFSET);
        node->value = record.score;
        NN_SET_FLAG(node, NN_FLAG_TT_CUTOFF);
        node->phase = _PHASE_FINISH_NODE;
        saveNode(node, gsIndex);
      }

    return;
  }

/* HEARTBEAT NEGAMAX: _PHASE_GEN_AND_ORDER
   Generate the moves available from the given node and append them to the arena. */
void expansion_step(unsigned int gsIndex, NegamaxNode* node)
  {
    unsigned int negamaxMoveBufferLength = restoreNegamaxMoveBufferLength();
    unsigned int numMoves, i, offset;
    NegamaxMove movesBuffer[_MAX_MOVES];
    signed int scores[_MAX_MOVES];
    signed int score;
    unsigned char killerFlag;
    unsigned char ttHint[_MOVE_BYTE_SIZE];

    memcpy(ttHint, node->bestMove, _MOVE_BYTE_SIZE);
    memcpy(queryGameStateBuffer, node->gs, _GAMESTATE_BYTE_SIZE);

    copyQuery2EvalGSInput();
    numMoves = getMoves();
                                                                    //  A nonterminal internal node must have at least one legal move.
                                                                    //  Reject invalid counts before asking JavaScript to copy the records.
    if(numMoves == 0 || numMoves > _MAX_MOVES || negamaxMoveBufferLength > _NEGAMAX_MOVE_ARENA_CAPACITY - numMoves)
      {
        inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET] = STATUS_ERROR;
        return;
      }

    node->value = -std::numeric_limits<float>::infinity();
    node->bestMove[0] = _NONE;
    node->bestMove[1] = _NONE;
    copyEvalOutput2AnswerMovesBuffer(numMoves);

    for(i = 0; i < numMoves; i++)
      {
        NegamaxMove& move = movesBuffer[i];
        offset = i * (_MOVE_BYTE_SIZE + 5);
        memcpy(move.moveByteArray, answerMovesBuffer + offset, _MOVE_BYTE_SIZE);
        memcpy(&score, answerMovesBuffer + offset + _MOVE_BYTE_SIZE, 4);
        move.quietMove = answerMovesBuffer[offset + _MOVE_BYTE_SIZE + 4];

        if(move.moveByteArray[0] >= _NONE || move.moveByteArray[1] >= _NONE || move.quietMove > MOVEFLAG_NOISY)
          {
            inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET] = STATUS_ERROR;
            return;
          }
                                                                    //  Avoid signed overflow when adding bonuses to a supplied int32 score.
        score = std::min(score, std::numeric_limits<int>::max() - MOVE_SORTING_TRANSPO_BEST_MOVE_BONUS - MOVE_SORTING_KILLER_MOVE_1_BONUS - 255);

        if(move.moveByteArray[0] == ttHint[0] && move.moveByteArray[1] == ttHint[1])
          score += MOVE_SORTING_TRANSPO_BEST_MOVE_BONUS;

        if(move.quietMove == MOVEFLAG_QUIET)
          {
            killerFlag = killerLookup(node->ply, move.moveByteArray[0], move.moveByteArray[1]);
            if(killerFlag == KILLER_FOUND_FIRST)
              score += MOVE_SORTING_KILLER_MOVE_1_BONUS;
            else if(killerFlag == KILLER_FOUND_SECOND)
              score += MOVE_SORTING_KILLER_MOVE_2_BONUS;
            score += historyLookup(node->gs[_PLAYER_BYTE_OFFSET], move.moveByteArray[0], move.moveByteArray[1]);
          }
        scores[i] = score;
      }

    node->moveOffset = negamaxMoveBufferLength;
    node->moveCount = numMoves;
    node->moveNextPtr = 0;
    quicksort(true, scores, movesBuffer, 0, numMoves - 1);

    for(i = 0; i < numMoves; i++)
      saveMove(movesBuffer + i, negamaxMoveBufferLength++);

    saveNegamaxMoveBufferLength(negamaxMoveBufferLength);
    node->phase = _PHASE_NEXT_MOVE;
    saveNode(node, gsIndex);
    return;
  }

/* HEARTBEAT NEGAMAX: _PHASE_NEXT_MOVE
   Push the next move to be explored. */
void nextMove_step(unsigned int gsIndex, NegamaxNode* node)
  {
    unsigned int negamaxSearchBufferLength;                         //  Size of the NODE stack.
    unsigned int globalMoveIndex;                                   //  Compute the global offset of NegamaxMoves into "negamaxMovesBuffer".
    NegamaxNode child;
    NegamaxMove move;
    unsigned int i;

    negamaxSearchBufferLength = restoreNegamaxSearchBufferLength(); //  Save the current length of the NODE stack, before addition of a child node.

    if(node->moveNextPtr >= node->moveCount)                        //  If there are no more moves, then we're done generating children for this node.
      {                                                             //  ( >= rather than == is the "belt + suspenders" approach.)
        node->phase = _PHASE_FINISH_NODE;
        saveNode(node, gsIndex);
        return;                                                     //  End heartbeat.
      }

    if(negamaxSearchBufferLength >= _NEGAMAX_NODE_STACK_CAPACITY)
      {
        inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET] = STATUS_ERROR;
        return;
      }

    globalMoveIndex = node->moveOffset + node->moveNextPtr;         //  Index into "negamaxMovesBuffer".
    restoreMove(globalMoveIndex, &move);                            //  Recover the NegamaxMove struct from the global byte-array.

    node->moveNextPtr++;                                            //  Point to the next move.
    node->phase = _PHASE_AFTER_CHILD;                               //  Advance this node's phase.
    saveNode(node, gsIndex);                                        //  Write the updated node.

    for(i = 0; i < _GAMESTATE_BYTE_SIZE; i++)                       //  Copy "node"s "gs" to "queryGameStateBuffer" for makeMove().
      queryGameStateBuffer[i] = node->gs[i];
    copyQuery2EvalGSInput();                                        //  Copy Negamax Module's "queryGameStateBuffer" to Evaluation Module's "inputGameStateBuffer".

    for(i = 0; i < _MOVE_BYTE_SIZE; i++)                            //  Copy the byte-array of the move to be made to "queryMoveBuffer" for makeMove().
      queryMoveBuffer[i] = move.moveByteArray[i];
    copyQuery2EvalMoveInput();                                      //  Copy Negamax Module's "queryMoveBuffer" to Evaluation Module's "inputMoveBuffer".

    makeMove();                                                     //  (Ask the Evaluation Module) Apply the move to the game state.

    copyEvalOutput2AnswerGSBuffer();                                //  Copy Evaluation Module's "outputGameStateBuffer" to Negamax Module's "answerGameStateBuffer".

    for(i = 0; i < _GAMESTATE_BYTE_SIZE; i++)                       //  Copy "answerGameStateBuffer" to child's "gs".
      child.gs[i] = answerGameStateBuffer[i];

    child.parent = gsIndex;                                         //  Fill in the child node, descended from the given node.
    child.parentMove[0] = move.moveByteArray[0];                    //  Move the parent made to get here.
    child.parentMove[1] = move.moveByteArray[1];
    child.bestMove[0] = _NONE;                                      //  Blank.
    child.bestMove[1] = _NONE;
    child.moveOffset = 0;                                           //  Blank.
    child.moveCount = 0;
    child.moveNextPtr = 0;

    child.depth = (signed char)(node->depth - 1);                   //  Depth/ply bookkeeping.
    child.ply = (unsigned char)(node->ply + 1);

    child.originalAlpha = -node->beta;                              //  Negamax window flip.
    child.alpha = -node->beta;
    child.beta = -node->alpha;
    child.value = -std::numeric_limits<float>::infinity();

    child.zhash = 0L;
    child.hIndex = 0;

    child.phase = _PHASE_ENTER_NODE;                                //  Receive at this phase.
    child.flags = 0;

    saveNode(&child, negamaxSearchBufferLength);                    //  Encode this new node at the end of the stack.
    saveNegamaxSearchBufferLength(negamaxSearchBufferLength + 1);   //  Increment the length of the stack.

    return;                                                         //  End heartbeat.
  }

/* HEARTBEAT NEGAMAX: _PHASE_AFTER_CHILD
   Incorporate the node's data into its parent. */
void afterChild_step(unsigned int gsIndex, NegamaxNode* node)
  {
    NegamaxNode parent;
    unsigned int parentIndex;
    NegamaxMove move;
    unsigned int moveIndex;
    unsigned int negamaxSearchBufferLength;
    float score;
    unsigned int i;

    bool bestUnset;
    bool valueUnset;
    float negInf = -std::numeric_limits<float>::infinity();         //  Ensure that a "best move" is stored, even if all positions are losing.

    parentIndex = node->parent;                                     //  Retrieve the index of the parent of the given node.
    if(parentIndex >= gsIndex)                                      //  Make sure this isn't the root node.
      {
                                                                    //  Indicate error if it is.
        inputParametersBuffer[PARAM_BUFFER_STATUS_OFFSET] = STATUS_ERROR;
        return;
      }

    restoreNode(parentIndex, &parent);
    bestUnset = (parent.bestMove[0] == _NONE);
    valueUnset = (parent.value == negInf);

    score = -node->value;                                           //  Negamax principle.
    moveIndex = parent.moveOffset + parent.moveNextPtr - 1;         //  Retrieve the index of the move the parent made to reach this node.
    restoreMove(moveIndex, &move);                                  //  Restore the move.

                                                                    //  Even if all positions are losing, store a "best move"
                                                                    //  so that we avoid returning the uninitialized (_NONE, _NONE).
    if(score > parent.value || (bestUnset && valueUnset))
      {
        parent.value = score;
        for(i = 0; i < _MOVE_BYTE_SIZE; i++)
          parent.bestMove[i] = node->parentMove[i];
      }

    if(score > parent.alpha)                                        //  Update parent's alpha.
      parent.alpha = score;
    if(parent.alpha >= parent.beta)                                 //  Cutoff.
      {
        if(parent.depth > 0 && move.quietMove == MOVEFLAG_QUIET)    //  The move is quiet.
          {
                                                                    //  This is a KILLER MOVE!
            killerAdd(parent.ply, move.moveByteArray[0], move.moveByteArray[1]);
                                                                    //  Update the HISTORY HEURISTIC.
            historyUpdate(parent.gs[_PLAYER_BYTE_OFFSET], move.moveByteArray[0], move.moveByteArray[1], (unsigned char)parent.depth);
          }

        parent.phase = _PHASE_FINISH_NODE;                          //  Parent's work is done.
      }
    else                                                            //  Not a cutoff.
      {
        if(parent.moveNextPtr >= parent.moveCount)
          parent.phase = _PHASE_FINISH_NODE;
        else
          parent.phase = _PHASE_NEXT_MOVE;
      }

    saveNode(&parent, parentIndex);                                 //  Save the parent.

    negamaxSearchBufferLength = restoreNegamaxSearchBufferLength(); //  Recover the length of the node stack.
    saveNegamaxSearchBufferLength(negamaxSearchBufferLength - 1);   //  Shorten the length of the node stack; effectively "popping" this node.

    return;
  }

/* HEARTBEAT NEGAMAX: _PHASE_FINISH_NODE
   Conditionally write to the Transpo Table and finish this node. */
void finishNode_step(unsigned int gsIndex, NegamaxNode* node)
  {
    TranspoRecord ttEntry;
    unsigned char currGen;
    unsigned char oldness;

    bool samePosition;
    bool replace;
    bool found;

    float v, a0, b;
    unsigned char ttType;
    unsigned int i;

    if(!NN_HAS_FLAG(node, NN_FLAG_TT_CUTOFF))
      {
        v = node->value;
        a0 = node->originalAlpha;
        b = node->beta;

        if(NN_HAS_FLAG(node, NN_FLAG_EXACT_EVAL))
          ttType = NODE_TYPE_PV;                                    //  Direct evaluation, not a searched bound.
        else if(v <= a0)
          ttType = NODE_TYPE_ALL;                                   //  Upper bound (fail-low).
        else if(v >= b)
          ttType = NODE_TYPE_CUT;                                   //  Lower bound (fail-high).
        else
          ttType = NODE_TYPE_PV;                                    //  Exact.

        currGen = getGeneration();                                  //  Get the current transposition-table generation.
                                                                    //  Recheck after descendants have written their entries.
        node->hIndex = findTranspoSlot(node->zhash, &ttEntry, &found);
                                                                    //  Recover whatever's at this address.
        deserializeTranspoRecord(transpositionTableBuffer + 1 + node->hIndex * _TRANSPO_RECORD_BYTE_SIZE, &ttEntry);
        oldness = generationAge(currGen, ttEntry.age);
        samePosition = found;
        replace = false;
                                                                    //  Either:
                                                                    //    This slot was free. Write.
                                                                    //  Or:
                                                                    //    This slot was occupied but too old to be useful anymore. Overwrite.
                                                                    //  Or:
                                                                    //    This slot was occupied but our information now comes from a deeper depth. Overwrite.
        if(ttEntry.age == 0)                                        //  Free slot.
          replace = true;
        else if(samePosition)                                       //  Same position: preserve the stronger information.
          {
            if(node->depth > ttEntry.depth || oldness >= _TRANSPO_AGE_THRESHOLD)
              replace = true;                                       //  New search is deeper.

            else if(node->depth == ttEntry.depth)
              {
                if(ttType == NODE_TYPE_PV)                          //  Exact information is always worth keeping at equal depth.
                  replace = true;
                else if(ttEntry.type == NODE_TYPE_PV)
                  replace = false;
                else if(ttType == NODE_TYPE_CUT && ttEntry.type == NODE_TYPE_CUT)
                  replace = (node->value > ttEntry.score);          //  Higher lower-bound is stronger.
                else if(ttType == NODE_TYPE_ALL && ttEntry.type == NODE_TYPE_ALL)
                  replace = (node->value < ttEntry.score);          //  Lower upper-bound is stronger.
                else
                  replace = true;                                   //  Different bound kinds.
              }
          }
                                                                    //  Different position: findTranspoSlot() normally sends us here
        else                                                        //  only because this is its chosen replacement slot.
          {
            if(oldness >= _TRANSPO_AGE_THRESHOLD)
              replace = true;
            else if(ttEntry.depth <= node->depth)
              replace = true;                                       //  Probe-limit/no-stale fallback: prefer the new record if at least as deep.
          }

        if(replace)
          {
            ttEntry.lock = node->zhash;                             //  Lock = Zobrist key.

            for(i = 0; i < _MOVE_BYTE_SIZE; i++)                    //  Copy the best move found for this state.
              ttEntry.bestMove[i] = node->bestMove[i];

            ttEntry.depth = node->depth;                            //  Save depth.
            ttEntry.score = node->value;                            //  Save value.
            ttEntry.type = ttType;                                  //  Save the type.
            ttEntry.age = currGen;                                  //  Set the age.
                                                                    //  Conditionally write back to buffer:
                                                                    //  if we didn't actually change anything, why bother writing?
            serializeTranspoRecord(&ttEntry, transpositionTableBuffer + 1 + node->hIndex * _TRANSPO_RECORD_BYTE_SIZE);
          }
      }

    if(node->moveCount > 0)                                         //  Only if this node generated moves at all (rather than early exiting).
      saveNegamaxMoveBufferLength(node->moveOffset);                //  Roll back the moves arena.

    if(node->parent == gsIndex)                                     //  Only the ROOT NODE has itself as its own parent.
      node->phase = _PHASE_COMPLETE;                                //  Prepare to write final output and report completion.
    else                                                            //  Else: set node phase to _PHASE_AFTER_CHILD so that this child updates its parent
      node->phase = _PHASE_AFTER_CHILD;                             //  and then pops itself.

    saveNode(node, gsIndex);
    return;
  }

/**************************************************************************************************
 Quicksort  */

void quicksort(bool desc, signed int* scores, NegamaxMove* moves, unsigned int lo, unsigned int hi)
  {
    unsigned int p;

    if(lo < hi)
      {
        p = partition(desc, scores, moves, lo, hi);

        if(p > lo)                                                  //  Recurse only over a nonempty left partition.
          quicksort(desc, scores, moves, lo, p - 1);                //  Left side: start quicksort.
        if(p < hi)                                                  //  Recurse only over a nonempty right partition.
          quicksort(desc, scores, moves, p + 1, hi);                //  Right side: start quicksort.
      }

    return;
  }

unsigned int partition(bool desc, signed int* scores, NegamaxMove* moves, unsigned int lo, unsigned int hi)
  {
    signed int pivot = scores[hi];
    unsigned int i = lo;
    unsigned int j;
    unsigned char k;
    signed int tmpSignedInt;
    NegamaxMove tmpMove;
    bool trigger;

    for(j = lo; j < hi; j++)
      {
        if(desc)
          trigger = (scores[j] > pivot);                            //  SORT DESCENDING.
        else
          trigger = (scores[j] < pivot);                            //  SORT ASCENDING.

        if(trigger)
          {
            tmpSignedInt = scores[i];                               //  Swap scores[i] with scores[j].
            scores[i]    = scores[j];
            scores[j]    = tmpSignedInt;

            for(k = 0; k < _MOVE_BYTE_SIZE; k++)                    //  tmp gets [i].
              tmpMove.moveByteArray[k] = moves[i].moveByteArray[k];
            tmpMove.quietMove = moves[i].quietMove;

            for(k = 0; k < _MOVE_BYTE_SIZE; k++)                    //  [i] gets [j].
              moves[i].moveByteArray[k] = moves[j].moveByteArray[k];
            moves[i].quietMove = moves[j].quietMove;

            for(k = 0; k < _MOVE_BYTE_SIZE; k++)                    //  [j] gets tmp.
              moves[j].moveByteArray[k] = tmpMove.moveByteArray[k];
            moves[j].quietMove = tmpMove.quietMove;

            i++;
          }
      }

    tmpSignedInt = scores[i];                                       //  Swap scores[i] with scores[hi].
    scores[i]    = scores[hi];
    scores[hi]   = tmpSignedInt;

    for(k = 0; k < _MOVE_BYTE_SIZE; k++)                            //  tmp gets [i].
      tmpMove.moveByteArray[k] = moves[i].moveByteArray[k];
    tmpMove.quietMove = moves[i].quietMove;

    for(k = 0; k < _MOVE_BYTE_SIZE; k++)                            //  [i] gets [hi].
      moves[i].moveByteArray[k] = moves[hi].moveByteArray[k];
    moves[i].quietMove = moves[hi].quietMove;

    for(k = 0; k < _MOVE_BYTE_SIZE; k++)                            //  [hi] gets tmp.
      moves[hi].moveByteArray[k] = tmpMove.moveByteArray[k];
    moves[hi].quietMove = tmpMove.quietMove;

    return i;
  }

/**************************************************************************************************
 Search-buffer functions  */

/* Read the first 4 bytes from "negamaxSearchBuffer" and return the unsigned int they describe. */
unsigned int restoreNegamaxSearchBufferLength(void)
  {
    unsigned char buffer4[4];
    unsigned int ui4;
    unsigned char i;

    for(i = 0; i < 4; i++)                                          //  Copy the first 4 bytes from the global buffer.
      buffer4[i] = negamaxSearchBuffer[i];
    memcpy(&ui4, buffer4, 4);                                       //  Force the 4-byte buffer into an unsigned int.
    return ui4;                                                     //  Return the unsigned int.
  }

/* Read the first 4 bytes from "negamaxMovesBuffer" and return the unsigned int they describe. */
unsigned int restoreNegamaxMoveBufferLength(void)
  {
    unsigned char buffer4[4];
    unsigned int ui4;
    unsigned char i;

    for(i = 0; i < 4; i++)                                          //  Copy the first 4 bytes from the global buffer.
      buffer4[i] = negamaxMovesBuffer[i];
    memcpy(&ui4, buffer4, 4);                                       //  Force the 4-byte buffer into an unsigned int.
    return ui4;                                                     //  Return the unsigned int.
  }

/* Write the given "len" to the first 4 bytes of "negamaxSearchBuffer". */
void saveNegamaxSearchBufferLength(unsigned int len)
  {
    unsigned char buffer4[4];
    unsigned char i;

    memcpy(buffer4, (unsigned char*)(&len), 4);                     //  Force unsigned int into 4-byte unsigned char buffer.
    for(i = 0; i < 4; i++)                                          //  Write 4-byte buffer to "negamaxSearchBuffer".
      negamaxSearchBuffer[i] = buffer4[i];

    return;
  }

/* Write the given "len" to the first 4 bytes of "negamaxMovesBuffer". */
void saveNegamaxMoveBufferLength(unsigned int len)
  {
    unsigned char buffer4[4];
    unsigned char i;

    memcpy(buffer4, (unsigned char*)(&len), 4);                     //  Force unsigned int into 4-byte unsigned char buffer.
    for(i = 0; i < 4; i++)                                          //  Write 4-byte buffer to "negamaxMovesBuffer".
      negamaxMovesBuffer[i] = buffer4[i];

    return;
  }

/* In "negamaxSearchBuffer", at an offset of "index" * sizeof(NegamaxNode), read the bytes there into the given struct, "node". */
void restoreNode(unsigned int index, NegamaxNode* node)
  {
    unsigned char buffer[_NEGAMAX_NODE_BYTE_SIZE];
    unsigned char buffer4[4];
    unsigned char buffer8[8];
    unsigned int ui4;
    float f4;
    unsigned long long ull8;

    unsigned int i, j;

    for(i = 0; i < _NEGAMAX_NODE_BYTE_SIZE; i++)                    //  Copy a slice of "negamaxSearchBuffer" to the local "buffer".
      buffer[i] = negamaxSearchBuffer[index * _NEGAMAX_NODE_BYTE_SIZE + 4 + i];

    i = 0;                                                          //  Reset "i" to iterate through local buffer.
    for(j = 0; j < _GAMESTATE_BYTE_SIZE; j++)                       //  Recover node's gamestate byte array from local buffer.
      node->gs[j] = buffer[i++];                                    //  NODE.GS

    for(j = 0; j < 4; j++)                                          //  Copy 4 bytes from the local buffer.
      buffer4[j] = buffer[i++];
    memcpy(&ui4, buffer4, 4);                                       //  Force the 4-byte buffer into an unsigned int.
    node->parent = ui4;                                             //  NODE.PARENT

    for(j = 0; j < _MOVE_BYTE_SIZE; j++)                            //  Recover node's parent-move from local buffer.
      node->parentMove[j] = buffer[i++];                            //  NODE.PARENTMOVE

    for(j = 0; j < _MOVE_BYTE_SIZE; j++)                            //  Recover node's best-move from local buffer.
      node->bestMove[j] = buffer[i++];                              //  NODE.BESTMOVE

    for(j = 0; j < 4; j++)                                          //  Copy 4 bytes from the local buffer.
      buffer4[j] = buffer[i++];
    memcpy(&ui4, buffer4, 4);                                       //  Force the 4-byte buffer into an unsigned int.
    node->moveOffset = ui4;                                         //  NODE.MOVEOFFSET

    for(j = 0; j < 4; j++)                                          //  Copy 4 bytes from the local buffer.
      buffer4[j] = buffer[i++];
    memcpy(&ui4, buffer4, 4);                                       //  Force the 4-byte buffer into an unsigned int.
    node->moveCount = ui4;                                          //  NODE.MOVECOUNT

    for(j = 0; j < 4; j++)                                          //  Copy 4 bytes from the local buffer.
      buffer4[j] = buffer[i++];
    memcpy(&ui4, buffer4, 4);                                       //  Force the 4-byte buffer into an unsigned int.
    node->moveNextPtr = ui4;                                        //  NODE.MOVENEXTPTR

    node->depth = (signed char)buffer[i++];                         //  NODE.DEPTH
    node->ply = (unsigned char)buffer[i++];                         //  NODE.PLY

    for(j = 0; j < 4; j++)                                          //  Copy 4 bytes from the local buffer.
      buffer4[j] = buffer[i++];
    memcpy(&f4, buffer4, 4);                                        //  Force the 4-byte buffer into a float.
    node->originalAlpha = f4;                                       //  NODE.ORIGINALALPHA

    for(j = 0; j < 4; j++)                                          //  Copy 4 bytes from the local buffer.
      buffer4[j] = buffer[i++];
    memcpy(&f4, buffer4, 4);                                        //  Force the 4-byte buffer into a float.
    node->alpha = f4;                                               //  NODE.ALPHA

    for(j = 0; j < 4; j++)                                          //  Copy 4 bytes from the local buffer.
      buffer4[j] = buffer[i++];
    memcpy(&f4, buffer4, 4);                                        //  Force the 4-byte buffer into a float.
    node->beta = f4;                                                //  NODE.BETA

    for(j = 0; j < 4; j++)                                          //  Copy 4 bytes from the local buffer.
      buffer4[j] = buffer[i++];
    memcpy(&f4, buffer4, 4);                                        //  Force the 4-byte buffer into a float.
    node->value = f4;                                               //  NODE.VALUE

    for(j = 0; j < 8; j++)                                          //  Copy 8 bytes from the local buffer.
      buffer8[j] = buffer[i++];
    memcpy(&ull8, buffer8, 8);                                      //  Force the 8-byte buffer into an unsigned long long.
    node->zhash = ull8;                                             //  NODE.ZHASH

    for(j = 0; j < 4; j++)                                          //  Copy 4 bytes from the local buffer.
      buffer4[j] = buffer[i++];
    memcpy(&ui4, buffer4, 4);                                       //  Force the 4-byte buffer into an unsigned int.
    node->hIndex = ui4;                                             //  NODE.HINDEX

    node->phase = buffer[i++];                                      //  NODE.PHASE
    node->flags = buffer[i++];                                      //  NODE.FLAGS

    return;
  }

/* Write bytes for the given struct "node" to "negamaxSearchBuffer" at an offset of "index" * sizeof(NegamaxNode). */
void saveNode(NegamaxNode* node, unsigned int index)
  {
    unsigned char buffer[_NEGAMAX_NODE_BYTE_SIZE];
    unsigned char buffer4[4];
    unsigned char buffer8[8];
    unsigned int ui4;
    float f4;
    unsigned long long ull8;

    unsigned int i, j;

    i = 0;
    for(j = 0; j < _GAMESTATE_BYTE_SIZE; j++)                       //  Copy node's gamestate byte array to buffer.
      buffer[i++] = node->gs[j];                                    //  NODE.GS

    ui4 = node->parent;                                             //  Copy node's parent index to buffer.
    memcpy(buffer4, (unsigned char*)(&ui4), 4);                     //  Force unsigned int into 4-byte unsigned char buffer.
    for(j = 0; j < 4; j++)                                          //  Append 4-byte buffer to buffer.
      buffer[i++] = buffer4[j];                                     //  NODE.PARENT

    for(j = 0; j < _MOVE_BYTE_SIZE; j++)                            //  Copy node's parent-move to buffer.
      buffer[i++] = node->parentMove[j];                            //  NODE.PARENTMOVE

    for(j = 0; j < _MOVE_BYTE_SIZE; j++)                            //  Copy node's best-move to buffer.
      buffer[i++] = node->bestMove[j];                              //  NODE.BESTMOVE

    ui4 = node->moveOffset;                                         //  Copy the node's move-offset to the buffer.
    memcpy(buffer4, (unsigned char*)(&ui4), 4);                     //  Force unsigned int into 4-byte unsigned char buffer.
    for(j = 0; j < 4; j++)                                          //  Append 4-byte buffer to buffer.
      buffer[i++] = buffer4[j];                                     //  NODE.MOVEOFFSET

    ui4 = node->moveCount;                                          //  Copy the node's move-count to the buffer.
    memcpy(buffer4, (unsigned char*)(&ui4), 4);                     //  Force unsigned int into 4-byte unsigned char buffer.
    for(j = 0; j < 4; j++)                                          //  Append 4-byte buffer to buffer.
      buffer[i++] = buffer4[j];                                     //  NODE.MOVECOUNT

    ui4 = node->moveNextPtr;                                        //  Copy the node's move-to-try-next to the buffer.
    memcpy(buffer4, (unsigned char*)(&ui4), 4);                     //  Force unsigned int into 4-byte unsigned char buffer.
    for(j = 0; j < 4; j++)                                          //  Append 4-byte buffer to buffer.
      buffer[i++] = buffer4[j];                                     //  NODE.MOVENEXTPTR

    buffer[i++] = (unsigned char)node->depth;                       //  NODE.DEPTH
    buffer[i++] = (unsigned char)node->ply;                         //  NODE.PLY

    f4 = node->originalAlpha;                                       //  Copy the node's originalAlpha to the buffer.
    memcpy(buffer4, (unsigned char*)(&f4), 4);                      //  Force float into 4-byte unsigned char buffer.
    for(j = 0; j < 4; j++)                                          //  Append 4-byte buffer to buffer.
      buffer[i++] = buffer4[j];                                     //  NODE.ORIGINALALPHA

    f4 = node->alpha;                                               //  Copy the node's alpha to the buffer.
    memcpy(buffer4, (unsigned char*)(&f4), 4);                      //  Force float into 4-byte unsigned char buffer.
    for(j = 0; j < 4; j++)                                          //  Append 4-byte buffer to buffer.
      buffer[i++] = buffer4[j];                                     //  NODE.ALPHA

    f4 = node->beta;                                                //  Copy the node's beta to the buffer.
    memcpy(buffer4, (unsigned char*)(&f4), 4);                      //  Force float into 4-byte unsigned char buffer.
    for(j = 0; j < 4; j++)                                          //  Append 4-byte buffer to buffer.
      buffer[i++] = buffer4[j];                                     //  NODE.BETA

    f4 = node->value;                                               //  Copy the node's value to the buffer.
    memcpy(buffer4, (unsigned char*)(&f4), 4);                      //  Force float into 4-byte unsigned char buffer.
    for(j = 0; j < 4; j++)                                          //  Append 4-byte buffer to buffer.
      buffer[i++] = buffer4[j];                                     //  NODE.VALUE

    ull8 = node->zhash;                                             //  Copy the node's zhash to the buffer.
    memcpy(buffer8, (unsigned char*)(&ull8), 8);                    //  Force unsigned long long into 8-byte unsigned char buffer.
    for(j = 0; j < 8; j++)                                          //  Append 8-byte buffer to buffer.
      buffer[i++] = buffer8[j];                                     //  NODE.ZHASH

    ui4 = node->hIndex;                                             //  Copy the node's hIndex to the buffer.
    memcpy(buffer4, (unsigned char*)(&ui4), 4);                     //  Force unsigned int into 4-byte unsigned char buffer.
    for(j = 0; j < 4; j++)                                          //  Append 4-byte buffer to buffer.
      buffer[i++] = buffer4[j];                                     //  NODE.HINDEX

    buffer[i++] = node->phase;                                      //  NODE.PHASE
    buffer[i++] = node->flags;                                      //  NODE.FLAGS

    for(i = 0; i < _NEGAMAX_NODE_BYTE_SIZE; i++)                    //  Now write "buffer" to an offset location in "negamaxSearchBuffer".
      negamaxSearchBuffer[index * _NEGAMAX_NODE_BYTE_SIZE + 4 + i] = buffer[i];

    return;
  }

/* In "negamaxMovesBuffer", at an offset of "index" * sizeof(NegamaxMove), read the bytes there into the given struct, "moveData". */
void restoreMove(unsigned int index, NegamaxMove* moveData)
  {
    unsigned char buffer[_NEGAMAX_MOVE_BYTE_SIZE];
    unsigned int i, j;

    for(i = 0; i < _NEGAMAX_MOVE_BYTE_SIZE; i++)                    //  Copy a slice of "negamaxMovesBuffer" to the local "buffer".
      buffer[i] = negamaxMovesBuffer[4 + index * _NEGAMAX_MOVE_BYTE_SIZE + i];

    i = 0;
    for(j = 0; j < _MOVE_BYTE_SIZE; j++)
      moveData->moveByteArray[j] = buffer[i++];                     //  MOVE.MOVEBYTEARRAY

    moveData->quietMove = buffer[i++];                              //  MOVE.QUIETMOVE

    return;
  }

/* Write bytes for the given Negamax move (byte array) to "negamaxMovesBuffer" at an offset of "index" * _MOVE_BYTE_SIZE. */
void saveMove(NegamaxMove* moveData, unsigned int index)
  {
    unsigned char buffer[_NEGAMAX_MOVE_BYTE_SIZE];
    unsigned int i, j;

    i = 0;
    for(j = 0; j < _MOVE_BYTE_SIZE; j++)
      buffer[i++] = moveData->moveByteArray[j];                     //  MOVE.MOVEBYTEARRAY

    buffer[i++] = moveData->quietMove;                              //  MOVE.QUIETMOVE

    for(i = 0; i < _NEGAMAX_MOVE_BYTE_SIZE; i++)                    //  Now write "buffer" to an offset location in "negamaxMovesBuffer".
      negamaxMovesBuffer[4 + index * _NEGAMAX_MOVE_BYTE_SIZE + i] = buffer[i];

    return;
  }

/**************************************************************************************************
 Zobrist hashing  */

inline unsigned char occupancy(const unsigned char* hashInputBuffer, unsigned char index)
  {
    return (hashInputBuffer[index >> 2] >> ((index & 3) << 1)) & 3;
  }

static inline unsigned long long zobristKey(unsigned int index)
  {
    unsigned long long key;                                         //  Copy 8 bytes from the serial buffer.
                                                                    //  Force the 8-byte buffer into an unsigned long long.
    memcpy(&key, &zobristHashBuffer[index * 8], sizeof(unsigned long long));
    return key;
  }

/* Hash the given byte array "hashInputBuffer". */
unsigned long long hash(unsigned char* hashInputBuffer)
  {
    unsigned long long h = 0ULL;
    unsigned char i, piece;

    for(i = 0; i < _NONE; i++)
      {
        piece = occupancy(hashInputBuffer, i);
        if(piece != _EMPTY)
          h ^= zobristKey((piece - 1) * _NONE + i);
      }

    if(hashInputBuffer[_PLAYER_BYTE_OFFSET] == _WHITE_TO_MOVE)      //  Hash the side to move.
      h ^= zobristKey(W_TO_MOVE);

    return h;
  }

/**************************************************************************************************
 Killer-move functions  */

/* Look up the given move, at the given ply.
   If this is the first (freshest) killer-move listed, then return 1.
   If this is the second (less fresh) killer-move listed, then return 2.
   If the given move, at the given ply is not found, return 0. */
unsigned char killerLookup(unsigned char ply, unsigned char from, unsigned char to)
  {
    unsigned int offset;

    if(from >= _NONE || to >= _NONE || ply >= _KILLER_MOVE_MAX_DEPTH)
      return KILLER_NOT_FOUND;

    offset = ply * _KILLER_MOVE_PER_PLY * _MOVE_BYTE_SIZE;

    from++;
    to++;

    if(killerMovesTableBuffer[offset] == from && killerMovesTableBuffer[offset + 1] == to)
      return KILLER_FOUND_FIRST;

    if(killerMovesTableBuffer[offset + 2] == from && killerMovesTableBuffer[offset + 3] == to)
      return KILLER_FOUND_SECOND;

    return KILLER_NOT_FOUND;
  }

/* Promote the given move to the first killer, demoting the old first. */
void killerAdd(unsigned char ply, unsigned char from, unsigned char to)
  {
    unsigned int offset;

    if(from >= _NONE || to >= _NONE || ply >= _KILLER_MOVE_MAX_DEPTH)
      return;

    offset = ply * _KILLER_MOVE_PER_PLY * _MOVE_BYTE_SIZE;

    from++;
    to++;

    if(killerMovesTableBuffer[offset] == from && killerMovesTableBuffer[offset + 1] == to)
      return;

    killerMovesTableBuffer[offset + 2] = killerMovesTableBuffer[offset];
    killerMovesTableBuffer[offset + 3] = killerMovesTableBuffer[offset + 1];

    killerMovesTableBuffer[offset]     = from;
    killerMovesTableBuffer[offset + 1] = to;

    return;
  }

/**************************************************************************************************
 History-heuristic functions  */

/* Look up the history score for a side, origin, and destination. */
signed int historyLookup(unsigned char toMove, unsigned char from, unsigned char to)
  {
    unsigned int offset;

    if(toMove > _BLACK_TO_MOVE || from >= _NONE || to >= _NONE)
      return 0;

    offset = (toMove * _NONE + from) * _NONE + to;

    return (signed int)historyTableBuffer[offset];
  }

/* Increment the history score by the square of the remaining depth. */
void historyUpdate(unsigned char toMove, unsigned char from, unsigned char to, unsigned char depth)
  {
    unsigned int inc, value, offset;

    if(toMove > _BLACK_TO_MOVE || from >= _NONE || to >= _NONE)
      return;

    offset = (toMove * _NONE + from) * _NONE + to;

    inc = depth * depth;
    value = historyTableBuffer[offset] + inc;

    historyTableBuffer[offset] = (value > 255) ? 255 : (unsigned char)value;

    return;
  }

/* Try to prevent the history table from becoming saturated.
   Call this from JavaScript every... 32 completed root searches.
   This will preserve the rankings but (hopefully) keep values from getting blown out. */
void ageHistoryTable(void)
  {
    unsigned int i;
    for(i = 0; i < sizeof(historyTableBuffer); i++)
        historyTableBuffer[i] >>= 1;
    return;
  }

/**************************************************************************************************
 Node Ctr++  */

void incrementNodeCtr(void)
  {
    unsigned int ctr;
    unsigned char buffer4[4];
    unsigned char i;

    for(i = 0; i < 4; i++)
      buffer4[i] = inputParametersBuffer[PARAM_BUFFER_NODESSEARCHED_OFFSET + i];

    memcpy(&ctr, buffer4, 4);                                       //  Force the 4-byte buffer into an unsigned int.

    ctr++;

    memcpy(buffer4, (unsigned char*)(&ctr), 4);                     //  Force the unsigned int into a 4-byte temp buffer.
    for(i = 0; i < 4; i++)                                          //  Copy bytes to parameters buffer.
      inputParametersBuffer[PARAM_BUFFER_NODESSEARCHED_OFFSET + i] = buffer4[i];

    return;
  }

/**************************************************************************************************
 Transposition-table functions.  */

/* Increase the generation stamp in the transposition table.
   Call this function from JavaScript when a new set of possible opponent moves is generated.
   When the transpo-table counter rolls over, we dump the entire table.
   Call between searches, not during an active search. */
void incTranspoTableGeneration(void)
  {
    incGeneration();
    return;
  }

unsigned int generationAge(unsigned char current, unsigned char stored)
  {
    if(stored == 0)
      return 255;                                                   //  0 signified an unused record.

    if(current >= stored)
      return current - stored;

    return (255u - stored) + current;
  }

unsigned int statsGet(unsigned int offset)
  {
    unsigned int value;
    memcpy(&value, statsBuffer + offset, 4);
    return value;
  }

void statsSet(unsigned int offset, unsigned int value)
  {
    memcpy(statsBuffer + offset, &value, 4);
    return;
  }

void statsIncrement(unsigned int offset)
  {
    unsigned int value = statsGet(offset);
    statsSet(offset, value + 1);
    return;
  }

void resetTTStats(void)
  {
    memset(statsBuffer, 0, _STATS_BUFFER_SIZE);
    return;
  }

unsigned int getTTProbes(void)
  {
    return statsGet(STATS_TT_PROBES_OFFSET);
  }

unsigned int getTTHits(void)
  {
    return statsGet(STATS_TT_HITS_OFFSET);
  }

unsigned int getTTDepthQualified(void)
  {
    return statsGet(STATS_TT_DEPTH_QUALIFIED_OFFSET);
  }

unsigned int getTTCutoffs(void)
  {
    return statsGet(STATS_TT_CUTOFFS_OFFSET);
  }
