#ifndef __ZOBRIST_H
#define __ZOBRIST_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#define ZHASH_TABLE_SIZE    129

#define _WHITE_PAWN        0x01
#define _BLACK_PAWN        0x02

#define W_A1                  0
#define W_B1                  1
#define W_C1                  2
#define W_D1                  3
#define W_E1                  4
#define W_F1                  5
#define W_G1                  6
#define W_H1                  7
#define W_A2                  8
#define W_B2                  9
#define W_C2                 10
#define W_D2                 11
#define W_E2                 12
#define W_F2                 13
#define W_G2                 14
#define W_H2                 15
#define W_A3                 16
#define W_B3                 17
#define W_C3                 18
#define W_D3                 19
#define W_E3                 20
#define W_F3                 21
#define W_G3                 22
#define W_H3                 23
#define W_A4                 24
#define W_B4                 25
#define W_C4                 26
#define W_D4                 27
#define W_E4                 28
#define W_F4                 29
#define W_G4                 30
#define W_H4                 31
#define W_A5                 32
#define W_B5                 33
#define W_C5                 34
#define W_D5                 35
#define W_E5                 36
#define W_F5                 37
#define W_G5                 38
#define W_H5                 39
#define W_A6                 40
#define W_B6                 41
#define W_C6                 42
#define W_D6                 43
#define W_E6                 44
#define W_F6                 45
#define W_G6                 46
#define W_H6                 47
#define W_A7                 48
#define W_B7                 49
#define W_C7                 50
#define W_D7                 51
#define W_E7                 52
#define W_F7                 53
#define W_G7                 54
#define W_H7                 55
#define W_A8                 56
#define W_B8                 57
#define W_C8                 58
#define W_D8                 59
#define W_E8                 60
#define W_F8                 61
#define W_G8                 62
#define W_H8                 63
#define B_A1                 64
#define B_B1                 65
#define B_C1                 66
#define B_D1                 67
#define B_E1                 68
#define B_F1                 69
#define B_G1                 70
#define B_H1                 71
#define B_A2                 72
#define B_B2                 73
#define B_C2                 74
#define B_D2                 75
#define B_E2                 76
#define B_F2                 77
#define B_G2                 78
#define B_H2                 79
#define B_A3                 80
#define B_B3                 81
#define B_C3                 82
#define B_D3                 83
#define B_E3                 84
#define B_F3                 85
#define B_G3                 86
#define B_H3                 87
#define B_A4                 88
#define B_B4                 89
#define B_C4                 90
#define B_D4                 91
#define B_E4                 92
#define B_F4                 93
#define B_G4                 94
#define B_H4                 95
#define B_A5                 96
#define B_B5                 97
#define B_C5                 98
#define B_D5                 99
#define B_E5                100
#define B_F5                101
#define B_G5                102
#define B_H5                103
#define B_A6                104
#define B_B6                105
#define B_C6                106
#define B_D6                107
#define B_E6                108
#define B_F6                109
#define B_G6                110
#define B_H6                111
#define B_A7                112
#define B_B7                113
#define B_C7                114
#define B_D7                115
#define B_E7                116
#define B_F7                117
#define B_G7                118
#define B_H7                119
#define B_A8                120
#define B_B8                121
#define B_C8                122
#define B_D8                123
#define B_E8                124
#define B_F8                125
#define B_G8                126
#define B_H8                127

#define W_TO_MOVE           128

/**************************************************************************************************
 Typedefs  */


/**************************************************************************************************
 Prototypes  */


/**************************************************************************************************
 Globals  */

/* Because it indexes into "zobristHashBuffer", the hash function is defined in negamax.cpp. */

#endif