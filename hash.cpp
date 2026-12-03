/*

 ./hash 85 85 85 85 0 0 0 0 0 0 0 0 170 170 170 170 0

 expected 7926657824836304102

*/

#include <stdio.h>
#include <stdlib.h>
#include <errno.h>

#include "zobrist.h"                                                /* Include the Zobrist hasher, which is an array of unsigned long longs (64-bit ints). */

#define _GAMESTATE_BYTE_SIZE                    17                  /* Number of bytes needed to encode a game state. */
#define _NONE                                   64                  /* Required as a "blank" value without including "gamestate.lsp". */
#define _PLAYER_BYTE_OFFSET                     16                  /* Side to move: 0 = White, 1 = Black. */
#define _EMPTY                                   0
#define _WHITE_TO_MOVE                           0
#define _BLACK_TO_MOVE                           1

/**************************************************************************************************
 Prototypes  */

unsigned long long hash(unsigned char*);

/**************************************************************************************************
 Globals  */

static const unsigned long long zobristHashTable[] = {2086014180669933691ULL,
                                                      10026663048575278778ULL,
                                                      2076955704141513466ULL,
                                                      16398316286616680606ULL,
                                                      5743223317591709121ULL,
                                                      8195689331202517611ULL,
                                                      990522798397766996ULL,
                                                      17558736331918319434ULL,
                                                      1509823897232829178ULL,
                                                      17067888612172375640ULL,
                                                      10990479698881923494ULL,
                                                      7898605495636712321ULL,
                                                      12099125773072878400ULL,
                                                      4944530881353502353ULL,
                                                      14072948325001549760ULL,
                                                      15921999721049017050ULL,
                                                      262544699537609816ULL,
                                                      5113098681573444426ULL,
                                                      3636515328807085756ULL,
                                                      18274413664779949741ULL,
                                                      3404251704053266581ULL,
                                                      7470808697265472809ULL,
                                                      4425232060621035195ULL,
                                                      14626520118677658387ULL,
                                                      408646682749600362ULL,
                                                      17062028930384813592ULL,
                                                      435337007467146752ULL,
                                                      1113568255383849163ULL,
                                                      16563353404634484943ULL,
                                                      2571128438303090066ULL,
                                                      457400592616601852ULL,
                                                      3368668056659141208ULL,
                                                      11435721472304972223ULL,
                                                      15697257433285913945ULL,
                                                      1213665151968254661ULL,
                                                      17806742662217839905ULL,
                                                      10958076756035220273ULL,
                                                      15256873501114949638ULL,
                                                      15378529912917968850ULL,
                                                      10827808619791167460ULL,
                                                      3668906382448818965ULL,
                                                      7506749097348089926ULL,
                                                      16920317854854810907ULL,
                                                      15772089683556494569ULL,
                                                      3528588280284136071ULL,
                                                      2332455467643620791ULL,
                                                      429560569422135712ULL,
                                                      9300440474514951215ULL,
                                                      8869676143474002452ULL,
                                                      10315638153631158706ULL,
                                                      15540157465575163009ULL,
                                                      15859180025737366101ULL,
                                                      4401657570451346162ULL,
                                                      10929007529093400378ULL,
                                                      9808494531326301926ULL,
                                                      10571836854307804110ULL,
                                                      1590734361218119753ULL,
                                                      4877268388576389635ULL,
                                                      10103408684092897202ULL,
                                                      3575610711951738084ULL,
                                                      2675677405746047805ULL,
                                                      13475409411274114873ULL,
                                                      7967605699534254646ULL,
                                                      2464237268975937162ULL,
                                                      7941477979109310891ULL,
                                                      14326176440293375434ULL,
                                                      11320293961073219146ULL,
                                                      13639039113222143953ULL,
                                                      9912110705787509001ULL,
                                                      16208948501699861414ULL,
                                                      14133121898954341591ULL,
                                                      8615464181282351947ULL,
                                                      15104655881506079927ULL,
                                                      3831547344262059797ULL,
                                                      10834256904624171971ULL,
                                                      10791564114385600868ULL,
                                                      868366032700908205ULL,
                                                      8959431718305103867ULL,
                                                      18021583858621838008ULL,
                                                      8204829709583152299ULL,
                                                      17725553094718318679ULL,
                                                      11663705641444747217ULL,
                                                      623923880863851538ULL,
                                                      15332110619999203953ULL,
                                                      7286935058200048870ULL,
                                                      5907096451253703285ULL,
                                                      14233204489452500800ULL,
                                                      2576719446220640088ULL,
                                                      6544460497330605346ULL,
                                                      945511172391822189ULL,
                                                      12802167248311847039ULL,
                                                      5042252690242777644ULL,
                                                      4944386593837234814ULL,
                                                      6394233802860093623ULL,
                                                      1788345824107721744ULL,
                                                      4707646386506972477ULL,
                                                      4444330491740986466ULL,
                                                      17220867317259092990ULL,
                                                      3617360684213404631ULL,
                                                      17610449711916598413ULL,
                                                      6896821729280184531ULL,
                                                      11272201699104187886ULL,
                                                      8382381661787694414ULL,
                                                      10236476745760600635ULL,
                                                      3441605423924921806ULL,
                                                      11572891978929375616ULL,
                                                      1992947369423366760ULL,
                                                      14557958275967288207ULL,
                                                      1397107671036907469ULL,
                                                      4827415269114144946ULL,
                                                      12711459007859656376ULL,
                                                      4221912002553349764ULL,
                                                      17779475757726254155ULL,
                                                      793301548490468970ULL,
                                                      7270465653872069283ULL,
                                                      17385108017998906754ULL,
                                                      8228204088294968076ULL,
                                                      1850585547139295846ULL,
                                                      216669575529702901ULL,
                                                      7913748749820218571ULL,
                                                      5569206418298139925ULL,
                                                      18238238714008053130ULL,
                                                      2270385684249853859ULL,
                                                      5647360661032545466ULL,
                                                      16025221277180812819ULL,
                                                      11670562885378202920ULL,
                                                      11429561828622077907ULL,
                                                      10113885449603297180ULL,
                                                      15491799198649206303ULL};

static_assert(sizeof(zobristHashTable) / sizeof(zobristHashTable[0]) == ZHASH_TABLE_SIZE, "Opening-book Zobrist table does not match its key namespace.");

/**************************************************************************************************
 Main  */

int main(int argc, char* argv[])
  {
    unsigned char inputByteArray[_GAMESTATE_BYTE_SIZE];
    unsigned long long h;
    unsigned char i;

    if(argc != _GAMESTATE_BYTE_SIZE + 1)
      {
        fprintf(stderr, "Usage: %s <17 decimal bytes>\n", argv[0]);
        return 1;
      }

    for(i = 0; i < _GAMESTATE_BYTE_SIZE; i++)
      {
        char* end;
        errno = 0;
        unsigned long value = strtoul(argv[1 + i], &end, 10);
        if(errno || end == argv[1 + i] || *end || value > 255 || argv[1 + i][0] == '-')
          {
            fprintf(stderr, "Invalid byte at offset %u\n", (unsigned int)i);
            return 1;
          }
        if((i == _PLAYER_BYTE_OFFSET && value > _BLACK_TO_MOVE) ||
           (i < _PLAYER_BYTE_OFFSET && (value & (value >> 1) & 0x55)))
          {
            fprintf(stderr, "Invalid packed game state at offset %u\n", (unsigned int)i);
            return 1;
          }
        inputByteArray[i] = (unsigned char)value;
      }

    h = hash(inputByteArray);
    printf("%llu", h);

    return 0;
  }

/**************************************************************************************************
 Zobrist hashing  */

inline unsigned char occupancy(const unsigned char* hashInputBuffer, unsigned char index)
  {
    return (hashInputBuffer[index >> 2] >> ((index & 3) << 1)) & 3;
  }

static inline unsigned long long zobristKey(unsigned int index)
  {
    return zobristHashTable[index];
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
