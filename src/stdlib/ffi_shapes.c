/* SPDX-License-Identifier: Apache-2.0 OR LicenseRef-Plumlang-Commercial-1.0 */
/*
 * Written by tools/ffi-shapes.sh (make ffi-shapes); do not edit.
 *
 * Every shape of foreign function (src/stdlib/ffi.h), called through a
 * function pointer of exactly its type: I is int64_t, D double, B bool
 * and P a pointer.
 */
#include "stdlib/ffi.h"

typedef int64_t I;
typedef double D;
typedef bool B;
typedef void *P;

bool plum_ffi_invoke(int shape, PlumFfiFn fn, const PlumFfiValue *a, PlumFfiValue *r) {
    switch (shape) {
    case 0:
        ((void(*)(void))fn)();
        return true;
    case 1:
        ((void(*)(I))fn)(a[0].i);
        return true;
    case 2:
        ((void(*)(D))fn)(a[0].d);
        return true;
    case 3:
        ((void(*)(B))fn)(a[0].b);
        return true;
    case 4:
        ((void(*)(P))fn)(a[0].p);
        return true;
    case 5:
        ((void(*)(I, I))fn)(a[0].i, a[1].i);
        return true;
    case 6:
        ((void(*)(I, D))fn)(a[0].i, a[1].d);
        return true;
    case 7:
        ((void(*)(I, B))fn)(a[0].i, a[1].b);
        return true;
    case 8:
        ((void(*)(I, P))fn)(a[0].i, a[1].p);
        return true;
    case 9:
        ((void(*)(D, I))fn)(a[0].d, a[1].i);
        return true;
    case 10:
        ((void(*)(D, D))fn)(a[0].d, a[1].d);
        return true;
    case 11:
        ((void(*)(D, B))fn)(a[0].d, a[1].b);
        return true;
    case 12:
        ((void(*)(D, P))fn)(a[0].d, a[1].p);
        return true;
    case 13:
        ((void(*)(B, I))fn)(a[0].b, a[1].i);
        return true;
    case 14:
        ((void(*)(B, D))fn)(a[0].b, a[1].d);
        return true;
    case 15:
        ((void(*)(B, B))fn)(a[0].b, a[1].b);
        return true;
    case 16:
        ((void(*)(B, P))fn)(a[0].b, a[1].p);
        return true;
    case 17:
        ((void(*)(P, I))fn)(a[0].p, a[1].i);
        return true;
    case 18:
        ((void(*)(P, D))fn)(a[0].p, a[1].d);
        return true;
    case 19:
        ((void(*)(P, B))fn)(a[0].p, a[1].b);
        return true;
    case 20:
        ((void(*)(P, P))fn)(a[0].p, a[1].p);
        return true;
    case 21:
        ((void(*)(I, I, I))fn)(a[0].i, a[1].i, a[2].i);
        return true;
    case 22:
        ((void(*)(I, I, D))fn)(a[0].i, a[1].i, a[2].d);
        return true;
    case 23:
        ((void(*)(I, I, B))fn)(a[0].i, a[1].i, a[2].b);
        return true;
    case 24:
        ((void(*)(I, I, P))fn)(a[0].i, a[1].i, a[2].p);
        return true;
    case 25:
        ((void(*)(I, D, I))fn)(a[0].i, a[1].d, a[2].i);
        return true;
    case 26:
        ((void(*)(I, D, D))fn)(a[0].i, a[1].d, a[2].d);
        return true;
    case 27:
        ((void(*)(I, D, B))fn)(a[0].i, a[1].d, a[2].b);
        return true;
    case 28:
        ((void(*)(I, D, P))fn)(a[0].i, a[1].d, a[2].p);
        return true;
    case 29:
        ((void(*)(I, B, I))fn)(a[0].i, a[1].b, a[2].i);
        return true;
    case 30:
        ((void(*)(I, B, D))fn)(a[0].i, a[1].b, a[2].d);
        return true;
    case 31:
        ((void(*)(I, B, B))fn)(a[0].i, a[1].b, a[2].b);
        return true;
    case 32:
        ((void(*)(I, B, P))fn)(a[0].i, a[1].b, a[2].p);
        return true;
    case 33:
        ((void(*)(I, P, I))fn)(a[0].i, a[1].p, a[2].i);
        return true;
    case 34:
        ((void(*)(I, P, D))fn)(a[0].i, a[1].p, a[2].d);
        return true;
    case 35:
        ((void(*)(I, P, B))fn)(a[0].i, a[1].p, a[2].b);
        return true;
    case 36:
        ((void(*)(I, P, P))fn)(a[0].i, a[1].p, a[2].p);
        return true;
    case 37:
        ((void(*)(D, I, I))fn)(a[0].d, a[1].i, a[2].i);
        return true;
    case 38:
        ((void(*)(D, I, D))fn)(a[0].d, a[1].i, a[2].d);
        return true;
    case 39:
        ((void(*)(D, I, B))fn)(a[0].d, a[1].i, a[2].b);
        return true;
    case 40:
        ((void(*)(D, I, P))fn)(a[0].d, a[1].i, a[2].p);
        return true;
    case 41:
        ((void(*)(D, D, I))fn)(a[0].d, a[1].d, a[2].i);
        return true;
    case 42:
        ((void(*)(D, D, D))fn)(a[0].d, a[1].d, a[2].d);
        return true;
    case 43:
        ((void(*)(D, D, B))fn)(a[0].d, a[1].d, a[2].b);
        return true;
    case 44:
        ((void(*)(D, D, P))fn)(a[0].d, a[1].d, a[2].p);
        return true;
    case 45:
        ((void(*)(D, B, I))fn)(a[0].d, a[1].b, a[2].i);
        return true;
    case 46:
        ((void(*)(D, B, D))fn)(a[0].d, a[1].b, a[2].d);
        return true;
    case 47:
        ((void(*)(D, B, B))fn)(a[0].d, a[1].b, a[2].b);
        return true;
    case 48:
        ((void(*)(D, B, P))fn)(a[0].d, a[1].b, a[2].p);
        return true;
    case 49:
        ((void(*)(D, P, I))fn)(a[0].d, a[1].p, a[2].i);
        return true;
    case 50:
        ((void(*)(D, P, D))fn)(a[0].d, a[1].p, a[2].d);
        return true;
    case 51:
        ((void(*)(D, P, B))fn)(a[0].d, a[1].p, a[2].b);
        return true;
    case 52:
        ((void(*)(D, P, P))fn)(a[0].d, a[1].p, a[2].p);
        return true;
    case 53:
        ((void(*)(B, I, I))fn)(a[0].b, a[1].i, a[2].i);
        return true;
    case 54:
        ((void(*)(B, I, D))fn)(a[0].b, a[1].i, a[2].d);
        return true;
    case 55:
        ((void(*)(B, I, B))fn)(a[0].b, a[1].i, a[2].b);
        return true;
    case 56:
        ((void(*)(B, I, P))fn)(a[0].b, a[1].i, a[2].p);
        return true;
    case 57:
        ((void(*)(B, D, I))fn)(a[0].b, a[1].d, a[2].i);
        return true;
    case 58:
        ((void(*)(B, D, D))fn)(a[0].b, a[1].d, a[2].d);
        return true;
    case 59:
        ((void(*)(B, D, B))fn)(a[0].b, a[1].d, a[2].b);
        return true;
    case 60:
        ((void(*)(B, D, P))fn)(a[0].b, a[1].d, a[2].p);
        return true;
    case 61:
        ((void(*)(B, B, I))fn)(a[0].b, a[1].b, a[2].i);
        return true;
    case 62:
        ((void(*)(B, B, D))fn)(a[0].b, a[1].b, a[2].d);
        return true;
    case 63:
        ((void(*)(B, B, B))fn)(a[0].b, a[1].b, a[2].b);
        return true;
    case 64:
        ((void(*)(B, B, P))fn)(a[0].b, a[1].b, a[2].p);
        return true;
    case 65:
        ((void(*)(B, P, I))fn)(a[0].b, a[1].p, a[2].i);
        return true;
    case 66:
        ((void(*)(B, P, D))fn)(a[0].b, a[1].p, a[2].d);
        return true;
    case 67:
        ((void(*)(B, P, B))fn)(a[0].b, a[1].p, a[2].b);
        return true;
    case 68:
        ((void(*)(B, P, P))fn)(a[0].b, a[1].p, a[2].p);
        return true;
    case 69:
        ((void(*)(P, I, I))fn)(a[0].p, a[1].i, a[2].i);
        return true;
    case 70:
        ((void(*)(P, I, D))fn)(a[0].p, a[1].i, a[2].d);
        return true;
    case 71:
        ((void(*)(P, I, B))fn)(a[0].p, a[1].i, a[2].b);
        return true;
    case 72:
        ((void(*)(P, I, P))fn)(a[0].p, a[1].i, a[2].p);
        return true;
    case 73:
        ((void(*)(P, D, I))fn)(a[0].p, a[1].d, a[2].i);
        return true;
    case 74:
        ((void(*)(P, D, D))fn)(a[0].p, a[1].d, a[2].d);
        return true;
    case 75:
        ((void(*)(P, D, B))fn)(a[0].p, a[1].d, a[2].b);
        return true;
    case 76:
        ((void(*)(P, D, P))fn)(a[0].p, a[1].d, a[2].p);
        return true;
    case 77:
        ((void(*)(P, B, I))fn)(a[0].p, a[1].b, a[2].i);
        return true;
    case 78:
        ((void(*)(P, B, D))fn)(a[0].p, a[1].b, a[2].d);
        return true;
    case 79:
        ((void(*)(P, B, B))fn)(a[0].p, a[1].b, a[2].b);
        return true;
    case 80:
        ((void(*)(P, B, P))fn)(a[0].p, a[1].b, a[2].p);
        return true;
    case 81:
        ((void(*)(P, P, I))fn)(a[0].p, a[1].p, a[2].i);
        return true;
    case 82:
        ((void(*)(P, P, D))fn)(a[0].p, a[1].p, a[2].d);
        return true;
    case 83:
        ((void(*)(P, P, B))fn)(a[0].p, a[1].p, a[2].b);
        return true;
    case 84:
        ((void(*)(P, P, P))fn)(a[0].p, a[1].p, a[2].p);
        return true;
    case 85:
        ((void(*)(I, I, I, I))fn)(a[0].i, a[1].i, a[2].i, a[3].i);
        return true;
    case 86:
        ((void(*)(I, I, I, D))fn)(a[0].i, a[1].i, a[2].i, a[3].d);
        return true;
    case 87:
        ((void(*)(I, I, I, B))fn)(a[0].i, a[1].i, a[2].i, a[3].b);
        return true;
    case 88:
        ((void(*)(I, I, I, P))fn)(a[0].i, a[1].i, a[2].i, a[3].p);
        return true;
    case 89:
        ((void(*)(I, I, D, I))fn)(a[0].i, a[1].i, a[2].d, a[3].i);
        return true;
    case 90:
        ((void(*)(I, I, D, D))fn)(a[0].i, a[1].i, a[2].d, a[3].d);
        return true;
    case 91:
        ((void(*)(I, I, D, B))fn)(a[0].i, a[1].i, a[2].d, a[3].b);
        return true;
    case 92:
        ((void(*)(I, I, D, P))fn)(a[0].i, a[1].i, a[2].d, a[3].p);
        return true;
    case 93:
        ((void(*)(I, I, B, I))fn)(a[0].i, a[1].i, a[2].b, a[3].i);
        return true;
    case 94:
        ((void(*)(I, I, B, D))fn)(a[0].i, a[1].i, a[2].b, a[3].d);
        return true;
    case 95:
        ((void(*)(I, I, B, B))fn)(a[0].i, a[1].i, a[2].b, a[3].b);
        return true;
    case 96:
        ((void(*)(I, I, B, P))fn)(a[0].i, a[1].i, a[2].b, a[3].p);
        return true;
    case 97:
        ((void(*)(I, I, P, I))fn)(a[0].i, a[1].i, a[2].p, a[3].i);
        return true;
    case 98:
        ((void(*)(I, I, P, D))fn)(a[0].i, a[1].i, a[2].p, a[3].d);
        return true;
    case 99:
        ((void(*)(I, I, P, B))fn)(a[0].i, a[1].i, a[2].p, a[3].b);
        return true;
    case 100:
        ((void(*)(I, I, P, P))fn)(a[0].i, a[1].i, a[2].p, a[3].p);
        return true;
    case 101:
        ((void(*)(I, D, I, I))fn)(a[0].i, a[1].d, a[2].i, a[3].i);
        return true;
    case 102:
        ((void(*)(I, D, I, D))fn)(a[0].i, a[1].d, a[2].i, a[3].d);
        return true;
    case 103:
        ((void(*)(I, D, I, B))fn)(a[0].i, a[1].d, a[2].i, a[3].b);
        return true;
    case 104:
        ((void(*)(I, D, I, P))fn)(a[0].i, a[1].d, a[2].i, a[3].p);
        return true;
    case 105:
        ((void(*)(I, D, D, I))fn)(a[0].i, a[1].d, a[2].d, a[3].i);
        return true;
    case 106:
        ((void(*)(I, D, D, D))fn)(a[0].i, a[1].d, a[2].d, a[3].d);
        return true;
    case 107:
        ((void(*)(I, D, D, B))fn)(a[0].i, a[1].d, a[2].d, a[3].b);
        return true;
    case 108:
        ((void(*)(I, D, D, P))fn)(a[0].i, a[1].d, a[2].d, a[3].p);
        return true;
    case 109:
        ((void(*)(I, D, B, I))fn)(a[0].i, a[1].d, a[2].b, a[3].i);
        return true;
    case 110:
        ((void(*)(I, D, B, D))fn)(a[0].i, a[1].d, a[2].b, a[3].d);
        return true;
    case 111:
        ((void(*)(I, D, B, B))fn)(a[0].i, a[1].d, a[2].b, a[3].b);
        return true;
    case 112:
        ((void(*)(I, D, B, P))fn)(a[0].i, a[1].d, a[2].b, a[3].p);
        return true;
    case 113:
        ((void(*)(I, D, P, I))fn)(a[0].i, a[1].d, a[2].p, a[3].i);
        return true;
    case 114:
        ((void(*)(I, D, P, D))fn)(a[0].i, a[1].d, a[2].p, a[3].d);
        return true;
    case 115:
        ((void(*)(I, D, P, B))fn)(a[0].i, a[1].d, a[2].p, a[3].b);
        return true;
    case 116:
        ((void(*)(I, D, P, P))fn)(a[0].i, a[1].d, a[2].p, a[3].p);
        return true;
    case 117:
        ((void(*)(I, B, I, I))fn)(a[0].i, a[1].b, a[2].i, a[3].i);
        return true;
    case 118:
        ((void(*)(I, B, I, D))fn)(a[0].i, a[1].b, a[2].i, a[3].d);
        return true;
    case 119:
        ((void(*)(I, B, I, B))fn)(a[0].i, a[1].b, a[2].i, a[3].b);
        return true;
    case 120:
        ((void(*)(I, B, I, P))fn)(a[0].i, a[1].b, a[2].i, a[3].p);
        return true;
    case 121:
        ((void(*)(I, B, D, I))fn)(a[0].i, a[1].b, a[2].d, a[3].i);
        return true;
    case 122:
        ((void(*)(I, B, D, D))fn)(a[0].i, a[1].b, a[2].d, a[3].d);
        return true;
    case 123:
        ((void(*)(I, B, D, B))fn)(a[0].i, a[1].b, a[2].d, a[3].b);
        return true;
    case 124:
        ((void(*)(I, B, D, P))fn)(a[0].i, a[1].b, a[2].d, a[3].p);
        return true;
    case 125:
        ((void(*)(I, B, B, I))fn)(a[0].i, a[1].b, a[2].b, a[3].i);
        return true;
    case 126:
        ((void(*)(I, B, B, D))fn)(a[0].i, a[1].b, a[2].b, a[3].d);
        return true;
    case 127:
        ((void(*)(I, B, B, B))fn)(a[0].i, a[1].b, a[2].b, a[3].b);
        return true;
    case 128:
        ((void(*)(I, B, B, P))fn)(a[0].i, a[1].b, a[2].b, a[3].p);
        return true;
    case 129:
        ((void(*)(I, B, P, I))fn)(a[0].i, a[1].b, a[2].p, a[3].i);
        return true;
    case 130:
        ((void(*)(I, B, P, D))fn)(a[0].i, a[1].b, a[2].p, a[3].d);
        return true;
    case 131:
        ((void(*)(I, B, P, B))fn)(a[0].i, a[1].b, a[2].p, a[3].b);
        return true;
    case 132:
        ((void(*)(I, B, P, P))fn)(a[0].i, a[1].b, a[2].p, a[3].p);
        return true;
    case 133:
        ((void(*)(I, P, I, I))fn)(a[0].i, a[1].p, a[2].i, a[3].i);
        return true;
    case 134:
        ((void(*)(I, P, I, D))fn)(a[0].i, a[1].p, a[2].i, a[3].d);
        return true;
    case 135:
        ((void(*)(I, P, I, B))fn)(a[0].i, a[1].p, a[2].i, a[3].b);
        return true;
    case 136:
        ((void(*)(I, P, I, P))fn)(a[0].i, a[1].p, a[2].i, a[3].p);
        return true;
    case 137:
        ((void(*)(I, P, D, I))fn)(a[0].i, a[1].p, a[2].d, a[3].i);
        return true;
    case 138:
        ((void(*)(I, P, D, D))fn)(a[0].i, a[1].p, a[2].d, a[3].d);
        return true;
    case 139:
        ((void(*)(I, P, D, B))fn)(a[0].i, a[1].p, a[2].d, a[3].b);
        return true;
    case 140:
        ((void(*)(I, P, D, P))fn)(a[0].i, a[1].p, a[2].d, a[3].p);
        return true;
    case 141:
        ((void(*)(I, P, B, I))fn)(a[0].i, a[1].p, a[2].b, a[3].i);
        return true;
    case 142:
        ((void(*)(I, P, B, D))fn)(a[0].i, a[1].p, a[2].b, a[3].d);
        return true;
    case 143:
        ((void(*)(I, P, B, B))fn)(a[0].i, a[1].p, a[2].b, a[3].b);
        return true;
    case 144:
        ((void(*)(I, P, B, P))fn)(a[0].i, a[1].p, a[2].b, a[3].p);
        return true;
    case 145:
        ((void(*)(I, P, P, I))fn)(a[0].i, a[1].p, a[2].p, a[3].i);
        return true;
    case 146:
        ((void(*)(I, P, P, D))fn)(a[0].i, a[1].p, a[2].p, a[3].d);
        return true;
    case 147:
        ((void(*)(I, P, P, B))fn)(a[0].i, a[1].p, a[2].p, a[3].b);
        return true;
    case 148:
        ((void(*)(I, P, P, P))fn)(a[0].i, a[1].p, a[2].p, a[3].p);
        return true;
    case 149:
        ((void(*)(D, I, I, I))fn)(a[0].d, a[1].i, a[2].i, a[3].i);
        return true;
    case 150:
        ((void(*)(D, I, I, D))fn)(a[0].d, a[1].i, a[2].i, a[3].d);
        return true;
    case 151:
        ((void(*)(D, I, I, B))fn)(a[0].d, a[1].i, a[2].i, a[3].b);
        return true;
    case 152:
        ((void(*)(D, I, I, P))fn)(a[0].d, a[1].i, a[2].i, a[3].p);
        return true;
    case 153:
        ((void(*)(D, I, D, I))fn)(a[0].d, a[1].i, a[2].d, a[3].i);
        return true;
    case 154:
        ((void(*)(D, I, D, D))fn)(a[0].d, a[1].i, a[2].d, a[3].d);
        return true;
    case 155:
        ((void(*)(D, I, D, B))fn)(a[0].d, a[1].i, a[2].d, a[3].b);
        return true;
    case 156:
        ((void(*)(D, I, D, P))fn)(a[0].d, a[1].i, a[2].d, a[3].p);
        return true;
    case 157:
        ((void(*)(D, I, B, I))fn)(a[0].d, a[1].i, a[2].b, a[3].i);
        return true;
    case 158:
        ((void(*)(D, I, B, D))fn)(a[0].d, a[1].i, a[2].b, a[3].d);
        return true;
    case 159:
        ((void(*)(D, I, B, B))fn)(a[0].d, a[1].i, a[2].b, a[3].b);
        return true;
    case 160:
        ((void(*)(D, I, B, P))fn)(a[0].d, a[1].i, a[2].b, a[3].p);
        return true;
    case 161:
        ((void(*)(D, I, P, I))fn)(a[0].d, a[1].i, a[2].p, a[3].i);
        return true;
    case 162:
        ((void(*)(D, I, P, D))fn)(a[0].d, a[1].i, a[2].p, a[3].d);
        return true;
    case 163:
        ((void(*)(D, I, P, B))fn)(a[0].d, a[1].i, a[2].p, a[3].b);
        return true;
    case 164:
        ((void(*)(D, I, P, P))fn)(a[0].d, a[1].i, a[2].p, a[3].p);
        return true;
    case 165:
        ((void(*)(D, D, I, I))fn)(a[0].d, a[1].d, a[2].i, a[3].i);
        return true;
    case 166:
        ((void(*)(D, D, I, D))fn)(a[0].d, a[1].d, a[2].i, a[3].d);
        return true;
    case 167:
        ((void(*)(D, D, I, B))fn)(a[0].d, a[1].d, a[2].i, a[3].b);
        return true;
    case 168:
        ((void(*)(D, D, I, P))fn)(a[0].d, a[1].d, a[2].i, a[3].p);
        return true;
    case 169:
        ((void(*)(D, D, D, I))fn)(a[0].d, a[1].d, a[2].d, a[3].i);
        return true;
    case 170:
        ((void(*)(D, D, D, D))fn)(a[0].d, a[1].d, a[2].d, a[3].d);
        return true;
    case 171:
        ((void(*)(D, D, D, B))fn)(a[0].d, a[1].d, a[2].d, a[3].b);
        return true;
    case 172:
        ((void(*)(D, D, D, P))fn)(a[0].d, a[1].d, a[2].d, a[3].p);
        return true;
    case 173:
        ((void(*)(D, D, B, I))fn)(a[0].d, a[1].d, a[2].b, a[3].i);
        return true;
    case 174:
        ((void(*)(D, D, B, D))fn)(a[0].d, a[1].d, a[2].b, a[3].d);
        return true;
    case 175:
        ((void(*)(D, D, B, B))fn)(a[0].d, a[1].d, a[2].b, a[3].b);
        return true;
    case 176:
        ((void(*)(D, D, B, P))fn)(a[0].d, a[1].d, a[2].b, a[3].p);
        return true;
    case 177:
        ((void(*)(D, D, P, I))fn)(a[0].d, a[1].d, a[2].p, a[3].i);
        return true;
    case 178:
        ((void(*)(D, D, P, D))fn)(a[0].d, a[1].d, a[2].p, a[3].d);
        return true;
    case 179:
        ((void(*)(D, D, P, B))fn)(a[0].d, a[1].d, a[2].p, a[3].b);
        return true;
    case 180:
        ((void(*)(D, D, P, P))fn)(a[0].d, a[1].d, a[2].p, a[3].p);
        return true;
    case 181:
        ((void(*)(D, B, I, I))fn)(a[0].d, a[1].b, a[2].i, a[3].i);
        return true;
    case 182:
        ((void(*)(D, B, I, D))fn)(a[0].d, a[1].b, a[2].i, a[3].d);
        return true;
    case 183:
        ((void(*)(D, B, I, B))fn)(a[0].d, a[1].b, a[2].i, a[3].b);
        return true;
    case 184:
        ((void(*)(D, B, I, P))fn)(a[0].d, a[1].b, a[2].i, a[3].p);
        return true;
    case 185:
        ((void(*)(D, B, D, I))fn)(a[0].d, a[1].b, a[2].d, a[3].i);
        return true;
    case 186:
        ((void(*)(D, B, D, D))fn)(a[0].d, a[1].b, a[2].d, a[3].d);
        return true;
    case 187:
        ((void(*)(D, B, D, B))fn)(a[0].d, a[1].b, a[2].d, a[3].b);
        return true;
    case 188:
        ((void(*)(D, B, D, P))fn)(a[0].d, a[1].b, a[2].d, a[3].p);
        return true;
    case 189:
        ((void(*)(D, B, B, I))fn)(a[0].d, a[1].b, a[2].b, a[3].i);
        return true;
    case 190:
        ((void(*)(D, B, B, D))fn)(a[0].d, a[1].b, a[2].b, a[3].d);
        return true;
    case 191:
        ((void(*)(D, B, B, B))fn)(a[0].d, a[1].b, a[2].b, a[3].b);
        return true;
    case 192:
        ((void(*)(D, B, B, P))fn)(a[0].d, a[1].b, a[2].b, a[3].p);
        return true;
    case 193:
        ((void(*)(D, B, P, I))fn)(a[0].d, a[1].b, a[2].p, a[3].i);
        return true;
    case 194:
        ((void(*)(D, B, P, D))fn)(a[0].d, a[1].b, a[2].p, a[3].d);
        return true;
    case 195:
        ((void(*)(D, B, P, B))fn)(a[0].d, a[1].b, a[2].p, a[3].b);
        return true;
    case 196:
        ((void(*)(D, B, P, P))fn)(a[0].d, a[1].b, a[2].p, a[3].p);
        return true;
    case 197:
        ((void(*)(D, P, I, I))fn)(a[0].d, a[1].p, a[2].i, a[3].i);
        return true;
    case 198:
        ((void(*)(D, P, I, D))fn)(a[0].d, a[1].p, a[2].i, a[3].d);
        return true;
    case 199:
        ((void(*)(D, P, I, B))fn)(a[0].d, a[1].p, a[2].i, a[3].b);
        return true;
    case 200:
        ((void(*)(D, P, I, P))fn)(a[0].d, a[1].p, a[2].i, a[3].p);
        return true;
    case 201:
        ((void(*)(D, P, D, I))fn)(a[0].d, a[1].p, a[2].d, a[3].i);
        return true;
    case 202:
        ((void(*)(D, P, D, D))fn)(a[0].d, a[1].p, a[2].d, a[3].d);
        return true;
    case 203:
        ((void(*)(D, P, D, B))fn)(a[0].d, a[1].p, a[2].d, a[3].b);
        return true;
    case 204:
        ((void(*)(D, P, D, P))fn)(a[0].d, a[1].p, a[2].d, a[3].p);
        return true;
    case 205:
        ((void(*)(D, P, B, I))fn)(a[0].d, a[1].p, a[2].b, a[3].i);
        return true;
    case 206:
        ((void(*)(D, P, B, D))fn)(a[0].d, a[1].p, a[2].b, a[3].d);
        return true;
    case 207:
        ((void(*)(D, P, B, B))fn)(a[0].d, a[1].p, a[2].b, a[3].b);
        return true;
    case 208:
        ((void(*)(D, P, B, P))fn)(a[0].d, a[1].p, a[2].b, a[3].p);
        return true;
    case 209:
        ((void(*)(D, P, P, I))fn)(a[0].d, a[1].p, a[2].p, a[3].i);
        return true;
    case 210:
        ((void(*)(D, P, P, D))fn)(a[0].d, a[1].p, a[2].p, a[3].d);
        return true;
    case 211:
        ((void(*)(D, P, P, B))fn)(a[0].d, a[1].p, a[2].p, a[3].b);
        return true;
    case 212:
        ((void(*)(D, P, P, P))fn)(a[0].d, a[1].p, a[2].p, a[3].p);
        return true;
    case 213:
        ((void(*)(B, I, I, I))fn)(a[0].b, a[1].i, a[2].i, a[3].i);
        return true;
    case 214:
        ((void(*)(B, I, I, D))fn)(a[0].b, a[1].i, a[2].i, a[3].d);
        return true;
    case 215:
        ((void(*)(B, I, I, B))fn)(a[0].b, a[1].i, a[2].i, a[3].b);
        return true;
    case 216:
        ((void(*)(B, I, I, P))fn)(a[0].b, a[1].i, a[2].i, a[3].p);
        return true;
    case 217:
        ((void(*)(B, I, D, I))fn)(a[0].b, a[1].i, a[2].d, a[3].i);
        return true;
    case 218:
        ((void(*)(B, I, D, D))fn)(a[0].b, a[1].i, a[2].d, a[3].d);
        return true;
    case 219:
        ((void(*)(B, I, D, B))fn)(a[0].b, a[1].i, a[2].d, a[3].b);
        return true;
    case 220:
        ((void(*)(B, I, D, P))fn)(a[0].b, a[1].i, a[2].d, a[3].p);
        return true;
    case 221:
        ((void(*)(B, I, B, I))fn)(a[0].b, a[1].i, a[2].b, a[3].i);
        return true;
    case 222:
        ((void(*)(B, I, B, D))fn)(a[0].b, a[1].i, a[2].b, a[3].d);
        return true;
    case 223:
        ((void(*)(B, I, B, B))fn)(a[0].b, a[1].i, a[2].b, a[3].b);
        return true;
    case 224:
        ((void(*)(B, I, B, P))fn)(a[0].b, a[1].i, a[2].b, a[3].p);
        return true;
    case 225:
        ((void(*)(B, I, P, I))fn)(a[0].b, a[1].i, a[2].p, a[3].i);
        return true;
    case 226:
        ((void(*)(B, I, P, D))fn)(a[0].b, a[1].i, a[2].p, a[3].d);
        return true;
    case 227:
        ((void(*)(B, I, P, B))fn)(a[0].b, a[1].i, a[2].p, a[3].b);
        return true;
    case 228:
        ((void(*)(B, I, P, P))fn)(a[0].b, a[1].i, a[2].p, a[3].p);
        return true;
    case 229:
        ((void(*)(B, D, I, I))fn)(a[0].b, a[1].d, a[2].i, a[3].i);
        return true;
    case 230:
        ((void(*)(B, D, I, D))fn)(a[0].b, a[1].d, a[2].i, a[3].d);
        return true;
    case 231:
        ((void(*)(B, D, I, B))fn)(a[0].b, a[1].d, a[2].i, a[3].b);
        return true;
    case 232:
        ((void(*)(B, D, I, P))fn)(a[0].b, a[1].d, a[2].i, a[3].p);
        return true;
    case 233:
        ((void(*)(B, D, D, I))fn)(a[0].b, a[1].d, a[2].d, a[3].i);
        return true;
    case 234:
        ((void(*)(B, D, D, D))fn)(a[0].b, a[1].d, a[2].d, a[3].d);
        return true;
    case 235:
        ((void(*)(B, D, D, B))fn)(a[0].b, a[1].d, a[2].d, a[3].b);
        return true;
    case 236:
        ((void(*)(B, D, D, P))fn)(a[0].b, a[1].d, a[2].d, a[3].p);
        return true;
    case 237:
        ((void(*)(B, D, B, I))fn)(a[0].b, a[1].d, a[2].b, a[3].i);
        return true;
    case 238:
        ((void(*)(B, D, B, D))fn)(a[0].b, a[1].d, a[2].b, a[3].d);
        return true;
    case 239:
        ((void(*)(B, D, B, B))fn)(a[0].b, a[1].d, a[2].b, a[3].b);
        return true;
    case 240:
        ((void(*)(B, D, B, P))fn)(a[0].b, a[1].d, a[2].b, a[3].p);
        return true;
    case 241:
        ((void(*)(B, D, P, I))fn)(a[0].b, a[1].d, a[2].p, a[3].i);
        return true;
    case 242:
        ((void(*)(B, D, P, D))fn)(a[0].b, a[1].d, a[2].p, a[3].d);
        return true;
    case 243:
        ((void(*)(B, D, P, B))fn)(a[0].b, a[1].d, a[2].p, a[3].b);
        return true;
    case 244:
        ((void(*)(B, D, P, P))fn)(a[0].b, a[1].d, a[2].p, a[3].p);
        return true;
    case 245:
        ((void(*)(B, B, I, I))fn)(a[0].b, a[1].b, a[2].i, a[3].i);
        return true;
    case 246:
        ((void(*)(B, B, I, D))fn)(a[0].b, a[1].b, a[2].i, a[3].d);
        return true;
    case 247:
        ((void(*)(B, B, I, B))fn)(a[0].b, a[1].b, a[2].i, a[3].b);
        return true;
    case 248:
        ((void(*)(B, B, I, P))fn)(a[0].b, a[1].b, a[2].i, a[3].p);
        return true;
    case 249:
        ((void(*)(B, B, D, I))fn)(a[0].b, a[1].b, a[2].d, a[3].i);
        return true;
    case 250:
        ((void(*)(B, B, D, D))fn)(a[0].b, a[1].b, a[2].d, a[3].d);
        return true;
    case 251:
        ((void(*)(B, B, D, B))fn)(a[0].b, a[1].b, a[2].d, a[3].b);
        return true;
    case 252:
        ((void(*)(B, B, D, P))fn)(a[0].b, a[1].b, a[2].d, a[3].p);
        return true;
    case 253:
        ((void(*)(B, B, B, I))fn)(a[0].b, a[1].b, a[2].b, a[3].i);
        return true;
    case 254:
        ((void(*)(B, B, B, D))fn)(a[0].b, a[1].b, a[2].b, a[3].d);
        return true;
    case 255:
        ((void(*)(B, B, B, B))fn)(a[0].b, a[1].b, a[2].b, a[3].b);
        return true;
    case 256:
        ((void(*)(B, B, B, P))fn)(a[0].b, a[1].b, a[2].b, a[3].p);
        return true;
    case 257:
        ((void(*)(B, B, P, I))fn)(a[0].b, a[1].b, a[2].p, a[3].i);
        return true;
    case 258:
        ((void(*)(B, B, P, D))fn)(a[0].b, a[1].b, a[2].p, a[3].d);
        return true;
    case 259:
        ((void(*)(B, B, P, B))fn)(a[0].b, a[1].b, a[2].p, a[3].b);
        return true;
    case 260:
        ((void(*)(B, B, P, P))fn)(a[0].b, a[1].b, a[2].p, a[3].p);
        return true;
    case 261:
        ((void(*)(B, P, I, I))fn)(a[0].b, a[1].p, a[2].i, a[3].i);
        return true;
    case 262:
        ((void(*)(B, P, I, D))fn)(a[0].b, a[1].p, a[2].i, a[3].d);
        return true;
    case 263:
        ((void(*)(B, P, I, B))fn)(a[0].b, a[1].p, a[2].i, a[3].b);
        return true;
    case 264:
        ((void(*)(B, P, I, P))fn)(a[0].b, a[1].p, a[2].i, a[3].p);
        return true;
    case 265:
        ((void(*)(B, P, D, I))fn)(a[0].b, a[1].p, a[2].d, a[3].i);
        return true;
    case 266:
        ((void(*)(B, P, D, D))fn)(a[0].b, a[1].p, a[2].d, a[3].d);
        return true;
    case 267:
        ((void(*)(B, P, D, B))fn)(a[0].b, a[1].p, a[2].d, a[3].b);
        return true;
    case 268:
        ((void(*)(B, P, D, P))fn)(a[0].b, a[1].p, a[2].d, a[3].p);
        return true;
    case 269:
        ((void(*)(B, P, B, I))fn)(a[0].b, a[1].p, a[2].b, a[3].i);
        return true;
    case 270:
        ((void(*)(B, P, B, D))fn)(a[0].b, a[1].p, a[2].b, a[3].d);
        return true;
    case 271:
        ((void(*)(B, P, B, B))fn)(a[0].b, a[1].p, a[2].b, a[3].b);
        return true;
    case 272:
        ((void(*)(B, P, B, P))fn)(a[0].b, a[1].p, a[2].b, a[3].p);
        return true;
    case 273:
        ((void(*)(B, P, P, I))fn)(a[0].b, a[1].p, a[2].p, a[3].i);
        return true;
    case 274:
        ((void(*)(B, P, P, D))fn)(a[0].b, a[1].p, a[2].p, a[3].d);
        return true;
    case 275:
        ((void(*)(B, P, P, B))fn)(a[0].b, a[1].p, a[2].p, a[3].b);
        return true;
    case 276:
        ((void(*)(B, P, P, P))fn)(a[0].b, a[1].p, a[2].p, a[3].p);
        return true;
    case 277:
        ((void(*)(P, I, I, I))fn)(a[0].p, a[1].i, a[2].i, a[3].i);
        return true;
    case 278:
        ((void(*)(P, I, I, D))fn)(a[0].p, a[1].i, a[2].i, a[3].d);
        return true;
    case 279:
        ((void(*)(P, I, I, B))fn)(a[0].p, a[1].i, a[2].i, a[3].b);
        return true;
    case 280:
        ((void(*)(P, I, I, P))fn)(a[0].p, a[1].i, a[2].i, a[3].p);
        return true;
    case 281:
        ((void(*)(P, I, D, I))fn)(a[0].p, a[1].i, a[2].d, a[3].i);
        return true;
    case 282:
        ((void(*)(P, I, D, D))fn)(a[0].p, a[1].i, a[2].d, a[3].d);
        return true;
    case 283:
        ((void(*)(P, I, D, B))fn)(a[0].p, a[1].i, a[2].d, a[3].b);
        return true;
    case 284:
        ((void(*)(P, I, D, P))fn)(a[0].p, a[1].i, a[2].d, a[3].p);
        return true;
    case 285:
        ((void(*)(P, I, B, I))fn)(a[0].p, a[1].i, a[2].b, a[3].i);
        return true;
    case 286:
        ((void(*)(P, I, B, D))fn)(a[0].p, a[1].i, a[2].b, a[3].d);
        return true;
    case 287:
        ((void(*)(P, I, B, B))fn)(a[0].p, a[1].i, a[2].b, a[3].b);
        return true;
    case 288:
        ((void(*)(P, I, B, P))fn)(a[0].p, a[1].i, a[2].b, a[3].p);
        return true;
    case 289:
        ((void(*)(P, I, P, I))fn)(a[0].p, a[1].i, a[2].p, a[3].i);
        return true;
    case 290:
        ((void(*)(P, I, P, D))fn)(a[0].p, a[1].i, a[2].p, a[3].d);
        return true;
    case 291:
        ((void(*)(P, I, P, B))fn)(a[0].p, a[1].i, a[2].p, a[3].b);
        return true;
    case 292:
        ((void(*)(P, I, P, P))fn)(a[0].p, a[1].i, a[2].p, a[3].p);
        return true;
    case 293:
        ((void(*)(P, D, I, I))fn)(a[0].p, a[1].d, a[2].i, a[3].i);
        return true;
    case 294:
        ((void(*)(P, D, I, D))fn)(a[0].p, a[1].d, a[2].i, a[3].d);
        return true;
    case 295:
        ((void(*)(P, D, I, B))fn)(a[0].p, a[1].d, a[2].i, a[3].b);
        return true;
    case 296:
        ((void(*)(P, D, I, P))fn)(a[0].p, a[1].d, a[2].i, a[3].p);
        return true;
    case 297:
        ((void(*)(P, D, D, I))fn)(a[0].p, a[1].d, a[2].d, a[3].i);
        return true;
    case 298:
        ((void(*)(P, D, D, D))fn)(a[0].p, a[1].d, a[2].d, a[3].d);
        return true;
    case 299:
        ((void(*)(P, D, D, B))fn)(a[0].p, a[1].d, a[2].d, a[3].b);
        return true;
    case 300:
        ((void(*)(P, D, D, P))fn)(a[0].p, a[1].d, a[2].d, a[3].p);
        return true;
    case 301:
        ((void(*)(P, D, B, I))fn)(a[0].p, a[1].d, a[2].b, a[3].i);
        return true;
    case 302:
        ((void(*)(P, D, B, D))fn)(a[0].p, a[1].d, a[2].b, a[3].d);
        return true;
    case 303:
        ((void(*)(P, D, B, B))fn)(a[0].p, a[1].d, a[2].b, a[3].b);
        return true;
    case 304:
        ((void(*)(P, D, B, P))fn)(a[0].p, a[1].d, a[2].b, a[3].p);
        return true;
    case 305:
        ((void(*)(P, D, P, I))fn)(a[0].p, a[1].d, a[2].p, a[3].i);
        return true;
    case 306:
        ((void(*)(P, D, P, D))fn)(a[0].p, a[1].d, a[2].p, a[3].d);
        return true;
    case 307:
        ((void(*)(P, D, P, B))fn)(a[0].p, a[1].d, a[2].p, a[3].b);
        return true;
    case 308:
        ((void(*)(P, D, P, P))fn)(a[0].p, a[1].d, a[2].p, a[3].p);
        return true;
    case 309:
        ((void(*)(P, B, I, I))fn)(a[0].p, a[1].b, a[2].i, a[3].i);
        return true;
    case 310:
        ((void(*)(P, B, I, D))fn)(a[0].p, a[1].b, a[2].i, a[3].d);
        return true;
    case 311:
        ((void(*)(P, B, I, B))fn)(a[0].p, a[1].b, a[2].i, a[3].b);
        return true;
    case 312:
        ((void(*)(P, B, I, P))fn)(a[0].p, a[1].b, a[2].i, a[3].p);
        return true;
    case 313:
        ((void(*)(P, B, D, I))fn)(a[0].p, a[1].b, a[2].d, a[3].i);
        return true;
    case 314:
        ((void(*)(P, B, D, D))fn)(a[0].p, a[1].b, a[2].d, a[3].d);
        return true;
    case 315:
        ((void(*)(P, B, D, B))fn)(a[0].p, a[1].b, a[2].d, a[3].b);
        return true;
    case 316:
        ((void(*)(P, B, D, P))fn)(a[0].p, a[1].b, a[2].d, a[3].p);
        return true;
    case 317:
        ((void(*)(P, B, B, I))fn)(a[0].p, a[1].b, a[2].b, a[3].i);
        return true;
    case 318:
        ((void(*)(P, B, B, D))fn)(a[0].p, a[1].b, a[2].b, a[3].d);
        return true;
    case 319:
        ((void(*)(P, B, B, B))fn)(a[0].p, a[1].b, a[2].b, a[3].b);
        return true;
    case 320:
        ((void(*)(P, B, B, P))fn)(a[0].p, a[1].b, a[2].b, a[3].p);
        return true;
    case 321:
        ((void(*)(P, B, P, I))fn)(a[0].p, a[1].b, a[2].p, a[3].i);
        return true;
    case 322:
        ((void(*)(P, B, P, D))fn)(a[0].p, a[1].b, a[2].p, a[3].d);
        return true;
    case 323:
        ((void(*)(P, B, P, B))fn)(a[0].p, a[1].b, a[2].p, a[3].b);
        return true;
    case 324:
        ((void(*)(P, B, P, P))fn)(a[0].p, a[1].b, a[2].p, a[3].p);
        return true;
    case 325:
        ((void(*)(P, P, I, I))fn)(a[0].p, a[1].p, a[2].i, a[3].i);
        return true;
    case 326:
        ((void(*)(P, P, I, D))fn)(a[0].p, a[1].p, a[2].i, a[3].d);
        return true;
    case 327:
        ((void(*)(P, P, I, B))fn)(a[0].p, a[1].p, a[2].i, a[3].b);
        return true;
    case 328:
        ((void(*)(P, P, I, P))fn)(a[0].p, a[1].p, a[2].i, a[3].p);
        return true;
    case 329:
        ((void(*)(P, P, D, I))fn)(a[0].p, a[1].p, a[2].d, a[3].i);
        return true;
    case 330:
        ((void(*)(P, P, D, D))fn)(a[0].p, a[1].p, a[2].d, a[3].d);
        return true;
    case 331:
        ((void(*)(P, P, D, B))fn)(a[0].p, a[1].p, a[2].d, a[3].b);
        return true;
    case 332:
        ((void(*)(P, P, D, P))fn)(a[0].p, a[1].p, a[2].d, a[3].p);
        return true;
    case 333:
        ((void(*)(P, P, B, I))fn)(a[0].p, a[1].p, a[2].b, a[3].i);
        return true;
    case 334:
        ((void(*)(P, P, B, D))fn)(a[0].p, a[1].p, a[2].b, a[3].d);
        return true;
    case 335:
        ((void(*)(P, P, B, B))fn)(a[0].p, a[1].p, a[2].b, a[3].b);
        return true;
    case 336:
        ((void(*)(P, P, B, P))fn)(a[0].p, a[1].p, a[2].b, a[3].p);
        return true;
    case 337:
        ((void(*)(P, P, P, I))fn)(a[0].p, a[1].p, a[2].p, a[3].i);
        return true;
    case 338:
        ((void(*)(P, P, P, D))fn)(a[0].p, a[1].p, a[2].p, a[3].d);
        return true;
    case 339:
        ((void(*)(P, P, P, B))fn)(a[0].p, a[1].p, a[2].p, a[3].b);
        return true;
    case 340:
        ((void(*)(P, P, P, P))fn)(a[0].p, a[1].p, a[2].p, a[3].p);
        return true;
    case 341:
        r->i = ((I(*)(void))fn)();
        return true;
    case 342:
        r->i = ((I(*)(I))fn)(a[0].i);
        return true;
    case 343:
        r->i = ((I(*)(D))fn)(a[0].d);
        return true;
    case 344:
        r->i = ((I(*)(B))fn)(a[0].b);
        return true;
    case 345:
        r->i = ((I(*)(P))fn)(a[0].p);
        return true;
    case 346:
        r->i = ((I(*)(I, I))fn)(a[0].i, a[1].i);
        return true;
    case 347:
        r->i = ((I(*)(I, D))fn)(a[0].i, a[1].d);
        return true;
    case 348:
        r->i = ((I(*)(I, B))fn)(a[0].i, a[1].b);
        return true;
    case 349:
        r->i = ((I(*)(I, P))fn)(a[0].i, a[1].p);
        return true;
    case 350:
        r->i = ((I(*)(D, I))fn)(a[0].d, a[1].i);
        return true;
    case 351:
        r->i = ((I(*)(D, D))fn)(a[0].d, a[1].d);
        return true;
    case 352:
        r->i = ((I(*)(D, B))fn)(a[0].d, a[1].b);
        return true;
    case 353:
        r->i = ((I(*)(D, P))fn)(a[0].d, a[1].p);
        return true;
    case 354:
        r->i = ((I(*)(B, I))fn)(a[0].b, a[1].i);
        return true;
    case 355:
        r->i = ((I(*)(B, D))fn)(a[0].b, a[1].d);
        return true;
    case 356:
        r->i = ((I(*)(B, B))fn)(a[0].b, a[1].b);
        return true;
    case 357:
        r->i = ((I(*)(B, P))fn)(a[0].b, a[1].p);
        return true;
    case 358:
        r->i = ((I(*)(P, I))fn)(a[0].p, a[1].i);
        return true;
    case 359:
        r->i = ((I(*)(P, D))fn)(a[0].p, a[1].d);
        return true;
    case 360:
        r->i = ((I(*)(P, B))fn)(a[0].p, a[1].b);
        return true;
    case 361:
        r->i = ((I(*)(P, P))fn)(a[0].p, a[1].p);
        return true;
    case 362:
        r->i = ((I(*)(I, I, I))fn)(a[0].i, a[1].i, a[2].i);
        return true;
    case 363:
        r->i = ((I(*)(I, I, D))fn)(a[0].i, a[1].i, a[2].d);
        return true;
    case 364:
        r->i = ((I(*)(I, I, B))fn)(a[0].i, a[1].i, a[2].b);
        return true;
    case 365:
        r->i = ((I(*)(I, I, P))fn)(a[0].i, a[1].i, a[2].p);
        return true;
    case 366:
        r->i = ((I(*)(I, D, I))fn)(a[0].i, a[1].d, a[2].i);
        return true;
    case 367:
        r->i = ((I(*)(I, D, D))fn)(a[0].i, a[1].d, a[2].d);
        return true;
    case 368:
        r->i = ((I(*)(I, D, B))fn)(a[0].i, a[1].d, a[2].b);
        return true;
    case 369:
        r->i = ((I(*)(I, D, P))fn)(a[0].i, a[1].d, a[2].p);
        return true;
    case 370:
        r->i = ((I(*)(I, B, I))fn)(a[0].i, a[1].b, a[2].i);
        return true;
    case 371:
        r->i = ((I(*)(I, B, D))fn)(a[0].i, a[1].b, a[2].d);
        return true;
    case 372:
        r->i = ((I(*)(I, B, B))fn)(a[0].i, a[1].b, a[2].b);
        return true;
    case 373:
        r->i = ((I(*)(I, B, P))fn)(a[0].i, a[1].b, a[2].p);
        return true;
    case 374:
        r->i = ((I(*)(I, P, I))fn)(a[0].i, a[1].p, a[2].i);
        return true;
    case 375:
        r->i = ((I(*)(I, P, D))fn)(a[0].i, a[1].p, a[2].d);
        return true;
    case 376:
        r->i = ((I(*)(I, P, B))fn)(a[0].i, a[1].p, a[2].b);
        return true;
    case 377:
        r->i = ((I(*)(I, P, P))fn)(a[0].i, a[1].p, a[2].p);
        return true;
    case 378:
        r->i = ((I(*)(D, I, I))fn)(a[0].d, a[1].i, a[2].i);
        return true;
    case 379:
        r->i = ((I(*)(D, I, D))fn)(a[0].d, a[1].i, a[2].d);
        return true;
    case 380:
        r->i = ((I(*)(D, I, B))fn)(a[0].d, a[1].i, a[2].b);
        return true;
    case 381:
        r->i = ((I(*)(D, I, P))fn)(a[0].d, a[1].i, a[2].p);
        return true;
    case 382:
        r->i = ((I(*)(D, D, I))fn)(a[0].d, a[1].d, a[2].i);
        return true;
    case 383:
        r->i = ((I(*)(D, D, D))fn)(a[0].d, a[1].d, a[2].d);
        return true;
    case 384:
        r->i = ((I(*)(D, D, B))fn)(a[0].d, a[1].d, a[2].b);
        return true;
    case 385:
        r->i = ((I(*)(D, D, P))fn)(a[0].d, a[1].d, a[2].p);
        return true;
    case 386:
        r->i = ((I(*)(D, B, I))fn)(a[0].d, a[1].b, a[2].i);
        return true;
    case 387:
        r->i = ((I(*)(D, B, D))fn)(a[0].d, a[1].b, a[2].d);
        return true;
    case 388:
        r->i = ((I(*)(D, B, B))fn)(a[0].d, a[1].b, a[2].b);
        return true;
    case 389:
        r->i = ((I(*)(D, B, P))fn)(a[0].d, a[1].b, a[2].p);
        return true;
    case 390:
        r->i = ((I(*)(D, P, I))fn)(a[0].d, a[1].p, a[2].i);
        return true;
    case 391:
        r->i = ((I(*)(D, P, D))fn)(a[0].d, a[1].p, a[2].d);
        return true;
    case 392:
        r->i = ((I(*)(D, P, B))fn)(a[0].d, a[1].p, a[2].b);
        return true;
    case 393:
        r->i = ((I(*)(D, P, P))fn)(a[0].d, a[1].p, a[2].p);
        return true;
    case 394:
        r->i = ((I(*)(B, I, I))fn)(a[0].b, a[1].i, a[2].i);
        return true;
    case 395:
        r->i = ((I(*)(B, I, D))fn)(a[0].b, a[1].i, a[2].d);
        return true;
    case 396:
        r->i = ((I(*)(B, I, B))fn)(a[0].b, a[1].i, a[2].b);
        return true;
    case 397:
        r->i = ((I(*)(B, I, P))fn)(a[0].b, a[1].i, a[2].p);
        return true;
    case 398:
        r->i = ((I(*)(B, D, I))fn)(a[0].b, a[1].d, a[2].i);
        return true;
    case 399:
        r->i = ((I(*)(B, D, D))fn)(a[0].b, a[1].d, a[2].d);
        return true;
    case 400:
        r->i = ((I(*)(B, D, B))fn)(a[0].b, a[1].d, a[2].b);
        return true;
    case 401:
        r->i = ((I(*)(B, D, P))fn)(a[0].b, a[1].d, a[2].p);
        return true;
    case 402:
        r->i = ((I(*)(B, B, I))fn)(a[0].b, a[1].b, a[2].i);
        return true;
    case 403:
        r->i = ((I(*)(B, B, D))fn)(a[0].b, a[1].b, a[2].d);
        return true;
    case 404:
        r->i = ((I(*)(B, B, B))fn)(a[0].b, a[1].b, a[2].b);
        return true;
    case 405:
        r->i = ((I(*)(B, B, P))fn)(a[0].b, a[1].b, a[2].p);
        return true;
    case 406:
        r->i = ((I(*)(B, P, I))fn)(a[0].b, a[1].p, a[2].i);
        return true;
    case 407:
        r->i = ((I(*)(B, P, D))fn)(a[0].b, a[1].p, a[2].d);
        return true;
    case 408:
        r->i = ((I(*)(B, P, B))fn)(a[0].b, a[1].p, a[2].b);
        return true;
    case 409:
        r->i = ((I(*)(B, P, P))fn)(a[0].b, a[1].p, a[2].p);
        return true;
    case 410:
        r->i = ((I(*)(P, I, I))fn)(a[0].p, a[1].i, a[2].i);
        return true;
    case 411:
        r->i = ((I(*)(P, I, D))fn)(a[0].p, a[1].i, a[2].d);
        return true;
    case 412:
        r->i = ((I(*)(P, I, B))fn)(a[0].p, a[1].i, a[2].b);
        return true;
    case 413:
        r->i = ((I(*)(P, I, P))fn)(a[0].p, a[1].i, a[2].p);
        return true;
    case 414:
        r->i = ((I(*)(P, D, I))fn)(a[0].p, a[1].d, a[2].i);
        return true;
    case 415:
        r->i = ((I(*)(P, D, D))fn)(a[0].p, a[1].d, a[2].d);
        return true;
    case 416:
        r->i = ((I(*)(P, D, B))fn)(a[0].p, a[1].d, a[2].b);
        return true;
    case 417:
        r->i = ((I(*)(P, D, P))fn)(a[0].p, a[1].d, a[2].p);
        return true;
    case 418:
        r->i = ((I(*)(P, B, I))fn)(a[0].p, a[1].b, a[2].i);
        return true;
    case 419:
        r->i = ((I(*)(P, B, D))fn)(a[0].p, a[1].b, a[2].d);
        return true;
    case 420:
        r->i = ((I(*)(P, B, B))fn)(a[0].p, a[1].b, a[2].b);
        return true;
    case 421:
        r->i = ((I(*)(P, B, P))fn)(a[0].p, a[1].b, a[2].p);
        return true;
    case 422:
        r->i = ((I(*)(P, P, I))fn)(a[0].p, a[1].p, a[2].i);
        return true;
    case 423:
        r->i = ((I(*)(P, P, D))fn)(a[0].p, a[1].p, a[2].d);
        return true;
    case 424:
        r->i = ((I(*)(P, P, B))fn)(a[0].p, a[1].p, a[2].b);
        return true;
    case 425:
        r->i = ((I(*)(P, P, P))fn)(a[0].p, a[1].p, a[2].p);
        return true;
    case 426:
        r->i = ((I(*)(I, I, I, I))fn)(a[0].i, a[1].i, a[2].i, a[3].i);
        return true;
    case 427:
        r->i = ((I(*)(I, I, I, D))fn)(a[0].i, a[1].i, a[2].i, a[3].d);
        return true;
    case 428:
        r->i = ((I(*)(I, I, I, B))fn)(a[0].i, a[1].i, a[2].i, a[3].b);
        return true;
    case 429:
        r->i = ((I(*)(I, I, I, P))fn)(a[0].i, a[1].i, a[2].i, a[3].p);
        return true;
    case 430:
        r->i = ((I(*)(I, I, D, I))fn)(a[0].i, a[1].i, a[2].d, a[3].i);
        return true;
    case 431:
        r->i = ((I(*)(I, I, D, D))fn)(a[0].i, a[1].i, a[2].d, a[3].d);
        return true;
    case 432:
        r->i = ((I(*)(I, I, D, B))fn)(a[0].i, a[1].i, a[2].d, a[3].b);
        return true;
    case 433:
        r->i = ((I(*)(I, I, D, P))fn)(a[0].i, a[1].i, a[2].d, a[3].p);
        return true;
    case 434:
        r->i = ((I(*)(I, I, B, I))fn)(a[0].i, a[1].i, a[2].b, a[3].i);
        return true;
    case 435:
        r->i = ((I(*)(I, I, B, D))fn)(a[0].i, a[1].i, a[2].b, a[3].d);
        return true;
    case 436:
        r->i = ((I(*)(I, I, B, B))fn)(a[0].i, a[1].i, a[2].b, a[3].b);
        return true;
    case 437:
        r->i = ((I(*)(I, I, B, P))fn)(a[0].i, a[1].i, a[2].b, a[3].p);
        return true;
    case 438:
        r->i = ((I(*)(I, I, P, I))fn)(a[0].i, a[1].i, a[2].p, a[3].i);
        return true;
    case 439:
        r->i = ((I(*)(I, I, P, D))fn)(a[0].i, a[1].i, a[2].p, a[3].d);
        return true;
    case 440:
        r->i = ((I(*)(I, I, P, B))fn)(a[0].i, a[1].i, a[2].p, a[3].b);
        return true;
    case 441:
        r->i = ((I(*)(I, I, P, P))fn)(a[0].i, a[1].i, a[2].p, a[3].p);
        return true;
    case 442:
        r->i = ((I(*)(I, D, I, I))fn)(a[0].i, a[1].d, a[2].i, a[3].i);
        return true;
    case 443:
        r->i = ((I(*)(I, D, I, D))fn)(a[0].i, a[1].d, a[2].i, a[3].d);
        return true;
    case 444:
        r->i = ((I(*)(I, D, I, B))fn)(a[0].i, a[1].d, a[2].i, a[3].b);
        return true;
    case 445:
        r->i = ((I(*)(I, D, I, P))fn)(a[0].i, a[1].d, a[2].i, a[3].p);
        return true;
    case 446:
        r->i = ((I(*)(I, D, D, I))fn)(a[0].i, a[1].d, a[2].d, a[3].i);
        return true;
    case 447:
        r->i = ((I(*)(I, D, D, D))fn)(a[0].i, a[1].d, a[2].d, a[3].d);
        return true;
    case 448:
        r->i = ((I(*)(I, D, D, B))fn)(a[0].i, a[1].d, a[2].d, a[3].b);
        return true;
    case 449:
        r->i = ((I(*)(I, D, D, P))fn)(a[0].i, a[1].d, a[2].d, a[3].p);
        return true;
    case 450:
        r->i = ((I(*)(I, D, B, I))fn)(a[0].i, a[1].d, a[2].b, a[3].i);
        return true;
    case 451:
        r->i = ((I(*)(I, D, B, D))fn)(a[0].i, a[1].d, a[2].b, a[3].d);
        return true;
    case 452:
        r->i = ((I(*)(I, D, B, B))fn)(a[0].i, a[1].d, a[2].b, a[3].b);
        return true;
    case 453:
        r->i = ((I(*)(I, D, B, P))fn)(a[0].i, a[1].d, a[2].b, a[3].p);
        return true;
    case 454:
        r->i = ((I(*)(I, D, P, I))fn)(a[0].i, a[1].d, a[2].p, a[3].i);
        return true;
    case 455:
        r->i = ((I(*)(I, D, P, D))fn)(a[0].i, a[1].d, a[2].p, a[3].d);
        return true;
    case 456:
        r->i = ((I(*)(I, D, P, B))fn)(a[0].i, a[1].d, a[2].p, a[3].b);
        return true;
    case 457:
        r->i = ((I(*)(I, D, P, P))fn)(a[0].i, a[1].d, a[2].p, a[3].p);
        return true;
    case 458:
        r->i = ((I(*)(I, B, I, I))fn)(a[0].i, a[1].b, a[2].i, a[3].i);
        return true;
    case 459:
        r->i = ((I(*)(I, B, I, D))fn)(a[0].i, a[1].b, a[2].i, a[3].d);
        return true;
    case 460:
        r->i = ((I(*)(I, B, I, B))fn)(a[0].i, a[1].b, a[2].i, a[3].b);
        return true;
    case 461:
        r->i = ((I(*)(I, B, I, P))fn)(a[0].i, a[1].b, a[2].i, a[3].p);
        return true;
    case 462:
        r->i = ((I(*)(I, B, D, I))fn)(a[0].i, a[1].b, a[2].d, a[3].i);
        return true;
    case 463:
        r->i = ((I(*)(I, B, D, D))fn)(a[0].i, a[1].b, a[2].d, a[3].d);
        return true;
    case 464:
        r->i = ((I(*)(I, B, D, B))fn)(a[0].i, a[1].b, a[2].d, a[3].b);
        return true;
    case 465:
        r->i = ((I(*)(I, B, D, P))fn)(a[0].i, a[1].b, a[2].d, a[3].p);
        return true;
    case 466:
        r->i = ((I(*)(I, B, B, I))fn)(a[0].i, a[1].b, a[2].b, a[3].i);
        return true;
    case 467:
        r->i = ((I(*)(I, B, B, D))fn)(a[0].i, a[1].b, a[2].b, a[3].d);
        return true;
    case 468:
        r->i = ((I(*)(I, B, B, B))fn)(a[0].i, a[1].b, a[2].b, a[3].b);
        return true;
    case 469:
        r->i = ((I(*)(I, B, B, P))fn)(a[0].i, a[1].b, a[2].b, a[3].p);
        return true;
    case 470:
        r->i = ((I(*)(I, B, P, I))fn)(a[0].i, a[1].b, a[2].p, a[3].i);
        return true;
    case 471:
        r->i = ((I(*)(I, B, P, D))fn)(a[0].i, a[1].b, a[2].p, a[3].d);
        return true;
    case 472:
        r->i = ((I(*)(I, B, P, B))fn)(a[0].i, a[1].b, a[2].p, a[3].b);
        return true;
    case 473:
        r->i = ((I(*)(I, B, P, P))fn)(a[0].i, a[1].b, a[2].p, a[3].p);
        return true;
    case 474:
        r->i = ((I(*)(I, P, I, I))fn)(a[0].i, a[1].p, a[2].i, a[3].i);
        return true;
    case 475:
        r->i = ((I(*)(I, P, I, D))fn)(a[0].i, a[1].p, a[2].i, a[3].d);
        return true;
    case 476:
        r->i = ((I(*)(I, P, I, B))fn)(a[0].i, a[1].p, a[2].i, a[3].b);
        return true;
    case 477:
        r->i = ((I(*)(I, P, I, P))fn)(a[0].i, a[1].p, a[2].i, a[3].p);
        return true;
    case 478:
        r->i = ((I(*)(I, P, D, I))fn)(a[0].i, a[1].p, a[2].d, a[3].i);
        return true;
    case 479:
        r->i = ((I(*)(I, P, D, D))fn)(a[0].i, a[1].p, a[2].d, a[3].d);
        return true;
    case 480:
        r->i = ((I(*)(I, P, D, B))fn)(a[0].i, a[1].p, a[2].d, a[3].b);
        return true;
    case 481:
        r->i = ((I(*)(I, P, D, P))fn)(a[0].i, a[1].p, a[2].d, a[3].p);
        return true;
    case 482:
        r->i = ((I(*)(I, P, B, I))fn)(a[0].i, a[1].p, a[2].b, a[3].i);
        return true;
    case 483:
        r->i = ((I(*)(I, P, B, D))fn)(a[0].i, a[1].p, a[2].b, a[3].d);
        return true;
    case 484:
        r->i = ((I(*)(I, P, B, B))fn)(a[0].i, a[1].p, a[2].b, a[3].b);
        return true;
    case 485:
        r->i = ((I(*)(I, P, B, P))fn)(a[0].i, a[1].p, a[2].b, a[3].p);
        return true;
    case 486:
        r->i = ((I(*)(I, P, P, I))fn)(a[0].i, a[1].p, a[2].p, a[3].i);
        return true;
    case 487:
        r->i = ((I(*)(I, P, P, D))fn)(a[0].i, a[1].p, a[2].p, a[3].d);
        return true;
    case 488:
        r->i = ((I(*)(I, P, P, B))fn)(a[0].i, a[1].p, a[2].p, a[3].b);
        return true;
    case 489:
        r->i = ((I(*)(I, P, P, P))fn)(a[0].i, a[1].p, a[2].p, a[3].p);
        return true;
    case 490:
        r->i = ((I(*)(D, I, I, I))fn)(a[0].d, a[1].i, a[2].i, a[3].i);
        return true;
    case 491:
        r->i = ((I(*)(D, I, I, D))fn)(a[0].d, a[1].i, a[2].i, a[3].d);
        return true;
    case 492:
        r->i = ((I(*)(D, I, I, B))fn)(a[0].d, a[1].i, a[2].i, a[3].b);
        return true;
    case 493:
        r->i = ((I(*)(D, I, I, P))fn)(a[0].d, a[1].i, a[2].i, a[3].p);
        return true;
    case 494:
        r->i = ((I(*)(D, I, D, I))fn)(a[0].d, a[1].i, a[2].d, a[3].i);
        return true;
    case 495:
        r->i = ((I(*)(D, I, D, D))fn)(a[0].d, a[1].i, a[2].d, a[3].d);
        return true;
    case 496:
        r->i = ((I(*)(D, I, D, B))fn)(a[0].d, a[1].i, a[2].d, a[3].b);
        return true;
    case 497:
        r->i = ((I(*)(D, I, D, P))fn)(a[0].d, a[1].i, a[2].d, a[3].p);
        return true;
    case 498:
        r->i = ((I(*)(D, I, B, I))fn)(a[0].d, a[1].i, a[2].b, a[3].i);
        return true;
    case 499:
        r->i = ((I(*)(D, I, B, D))fn)(a[0].d, a[1].i, a[2].b, a[3].d);
        return true;
    case 500:
        r->i = ((I(*)(D, I, B, B))fn)(a[0].d, a[1].i, a[2].b, a[3].b);
        return true;
    case 501:
        r->i = ((I(*)(D, I, B, P))fn)(a[0].d, a[1].i, a[2].b, a[3].p);
        return true;
    case 502:
        r->i = ((I(*)(D, I, P, I))fn)(a[0].d, a[1].i, a[2].p, a[3].i);
        return true;
    case 503:
        r->i = ((I(*)(D, I, P, D))fn)(a[0].d, a[1].i, a[2].p, a[3].d);
        return true;
    case 504:
        r->i = ((I(*)(D, I, P, B))fn)(a[0].d, a[1].i, a[2].p, a[3].b);
        return true;
    case 505:
        r->i = ((I(*)(D, I, P, P))fn)(a[0].d, a[1].i, a[2].p, a[3].p);
        return true;
    case 506:
        r->i = ((I(*)(D, D, I, I))fn)(a[0].d, a[1].d, a[2].i, a[3].i);
        return true;
    case 507:
        r->i = ((I(*)(D, D, I, D))fn)(a[0].d, a[1].d, a[2].i, a[3].d);
        return true;
    case 508:
        r->i = ((I(*)(D, D, I, B))fn)(a[0].d, a[1].d, a[2].i, a[3].b);
        return true;
    case 509:
        r->i = ((I(*)(D, D, I, P))fn)(a[0].d, a[1].d, a[2].i, a[3].p);
        return true;
    case 510:
        r->i = ((I(*)(D, D, D, I))fn)(a[0].d, a[1].d, a[2].d, a[3].i);
        return true;
    case 511:
        r->i = ((I(*)(D, D, D, D))fn)(a[0].d, a[1].d, a[2].d, a[3].d);
        return true;
    case 512:
        r->i = ((I(*)(D, D, D, B))fn)(a[0].d, a[1].d, a[2].d, a[3].b);
        return true;
    case 513:
        r->i = ((I(*)(D, D, D, P))fn)(a[0].d, a[1].d, a[2].d, a[3].p);
        return true;
    case 514:
        r->i = ((I(*)(D, D, B, I))fn)(a[0].d, a[1].d, a[2].b, a[3].i);
        return true;
    case 515:
        r->i = ((I(*)(D, D, B, D))fn)(a[0].d, a[1].d, a[2].b, a[3].d);
        return true;
    case 516:
        r->i = ((I(*)(D, D, B, B))fn)(a[0].d, a[1].d, a[2].b, a[3].b);
        return true;
    case 517:
        r->i = ((I(*)(D, D, B, P))fn)(a[0].d, a[1].d, a[2].b, a[3].p);
        return true;
    case 518:
        r->i = ((I(*)(D, D, P, I))fn)(a[0].d, a[1].d, a[2].p, a[3].i);
        return true;
    case 519:
        r->i = ((I(*)(D, D, P, D))fn)(a[0].d, a[1].d, a[2].p, a[3].d);
        return true;
    case 520:
        r->i = ((I(*)(D, D, P, B))fn)(a[0].d, a[1].d, a[2].p, a[3].b);
        return true;
    case 521:
        r->i = ((I(*)(D, D, P, P))fn)(a[0].d, a[1].d, a[2].p, a[3].p);
        return true;
    case 522:
        r->i = ((I(*)(D, B, I, I))fn)(a[0].d, a[1].b, a[2].i, a[3].i);
        return true;
    case 523:
        r->i = ((I(*)(D, B, I, D))fn)(a[0].d, a[1].b, a[2].i, a[3].d);
        return true;
    case 524:
        r->i = ((I(*)(D, B, I, B))fn)(a[0].d, a[1].b, a[2].i, a[3].b);
        return true;
    case 525:
        r->i = ((I(*)(D, B, I, P))fn)(a[0].d, a[1].b, a[2].i, a[3].p);
        return true;
    case 526:
        r->i = ((I(*)(D, B, D, I))fn)(a[0].d, a[1].b, a[2].d, a[3].i);
        return true;
    case 527:
        r->i = ((I(*)(D, B, D, D))fn)(a[0].d, a[1].b, a[2].d, a[3].d);
        return true;
    case 528:
        r->i = ((I(*)(D, B, D, B))fn)(a[0].d, a[1].b, a[2].d, a[3].b);
        return true;
    case 529:
        r->i = ((I(*)(D, B, D, P))fn)(a[0].d, a[1].b, a[2].d, a[3].p);
        return true;
    case 530:
        r->i = ((I(*)(D, B, B, I))fn)(a[0].d, a[1].b, a[2].b, a[3].i);
        return true;
    case 531:
        r->i = ((I(*)(D, B, B, D))fn)(a[0].d, a[1].b, a[2].b, a[3].d);
        return true;
    case 532:
        r->i = ((I(*)(D, B, B, B))fn)(a[0].d, a[1].b, a[2].b, a[3].b);
        return true;
    case 533:
        r->i = ((I(*)(D, B, B, P))fn)(a[0].d, a[1].b, a[2].b, a[3].p);
        return true;
    case 534:
        r->i = ((I(*)(D, B, P, I))fn)(a[0].d, a[1].b, a[2].p, a[3].i);
        return true;
    case 535:
        r->i = ((I(*)(D, B, P, D))fn)(a[0].d, a[1].b, a[2].p, a[3].d);
        return true;
    case 536:
        r->i = ((I(*)(D, B, P, B))fn)(a[0].d, a[1].b, a[2].p, a[3].b);
        return true;
    case 537:
        r->i = ((I(*)(D, B, P, P))fn)(a[0].d, a[1].b, a[2].p, a[3].p);
        return true;
    case 538:
        r->i = ((I(*)(D, P, I, I))fn)(a[0].d, a[1].p, a[2].i, a[3].i);
        return true;
    case 539:
        r->i = ((I(*)(D, P, I, D))fn)(a[0].d, a[1].p, a[2].i, a[3].d);
        return true;
    case 540:
        r->i = ((I(*)(D, P, I, B))fn)(a[0].d, a[1].p, a[2].i, a[3].b);
        return true;
    case 541:
        r->i = ((I(*)(D, P, I, P))fn)(a[0].d, a[1].p, a[2].i, a[3].p);
        return true;
    case 542:
        r->i = ((I(*)(D, P, D, I))fn)(a[0].d, a[1].p, a[2].d, a[3].i);
        return true;
    case 543:
        r->i = ((I(*)(D, P, D, D))fn)(a[0].d, a[1].p, a[2].d, a[3].d);
        return true;
    case 544:
        r->i = ((I(*)(D, P, D, B))fn)(a[0].d, a[1].p, a[2].d, a[3].b);
        return true;
    case 545:
        r->i = ((I(*)(D, P, D, P))fn)(a[0].d, a[1].p, a[2].d, a[3].p);
        return true;
    case 546:
        r->i = ((I(*)(D, P, B, I))fn)(a[0].d, a[1].p, a[2].b, a[3].i);
        return true;
    case 547:
        r->i = ((I(*)(D, P, B, D))fn)(a[0].d, a[1].p, a[2].b, a[3].d);
        return true;
    case 548:
        r->i = ((I(*)(D, P, B, B))fn)(a[0].d, a[1].p, a[2].b, a[3].b);
        return true;
    case 549:
        r->i = ((I(*)(D, P, B, P))fn)(a[0].d, a[1].p, a[2].b, a[3].p);
        return true;
    case 550:
        r->i = ((I(*)(D, P, P, I))fn)(a[0].d, a[1].p, a[2].p, a[3].i);
        return true;
    case 551:
        r->i = ((I(*)(D, P, P, D))fn)(a[0].d, a[1].p, a[2].p, a[3].d);
        return true;
    case 552:
        r->i = ((I(*)(D, P, P, B))fn)(a[0].d, a[1].p, a[2].p, a[3].b);
        return true;
    case 553:
        r->i = ((I(*)(D, P, P, P))fn)(a[0].d, a[1].p, a[2].p, a[3].p);
        return true;
    case 554:
        r->i = ((I(*)(B, I, I, I))fn)(a[0].b, a[1].i, a[2].i, a[3].i);
        return true;
    case 555:
        r->i = ((I(*)(B, I, I, D))fn)(a[0].b, a[1].i, a[2].i, a[3].d);
        return true;
    case 556:
        r->i = ((I(*)(B, I, I, B))fn)(a[0].b, a[1].i, a[2].i, a[3].b);
        return true;
    case 557:
        r->i = ((I(*)(B, I, I, P))fn)(a[0].b, a[1].i, a[2].i, a[3].p);
        return true;
    case 558:
        r->i = ((I(*)(B, I, D, I))fn)(a[0].b, a[1].i, a[2].d, a[3].i);
        return true;
    case 559:
        r->i = ((I(*)(B, I, D, D))fn)(a[0].b, a[1].i, a[2].d, a[3].d);
        return true;
    case 560:
        r->i = ((I(*)(B, I, D, B))fn)(a[0].b, a[1].i, a[2].d, a[3].b);
        return true;
    case 561:
        r->i = ((I(*)(B, I, D, P))fn)(a[0].b, a[1].i, a[2].d, a[3].p);
        return true;
    case 562:
        r->i = ((I(*)(B, I, B, I))fn)(a[0].b, a[1].i, a[2].b, a[3].i);
        return true;
    case 563:
        r->i = ((I(*)(B, I, B, D))fn)(a[0].b, a[1].i, a[2].b, a[3].d);
        return true;
    case 564:
        r->i = ((I(*)(B, I, B, B))fn)(a[0].b, a[1].i, a[2].b, a[3].b);
        return true;
    case 565:
        r->i = ((I(*)(B, I, B, P))fn)(a[0].b, a[1].i, a[2].b, a[3].p);
        return true;
    case 566:
        r->i = ((I(*)(B, I, P, I))fn)(a[0].b, a[1].i, a[2].p, a[3].i);
        return true;
    case 567:
        r->i = ((I(*)(B, I, P, D))fn)(a[0].b, a[1].i, a[2].p, a[3].d);
        return true;
    case 568:
        r->i = ((I(*)(B, I, P, B))fn)(a[0].b, a[1].i, a[2].p, a[3].b);
        return true;
    case 569:
        r->i = ((I(*)(B, I, P, P))fn)(a[0].b, a[1].i, a[2].p, a[3].p);
        return true;
    case 570:
        r->i = ((I(*)(B, D, I, I))fn)(a[0].b, a[1].d, a[2].i, a[3].i);
        return true;
    case 571:
        r->i = ((I(*)(B, D, I, D))fn)(a[0].b, a[1].d, a[2].i, a[3].d);
        return true;
    case 572:
        r->i = ((I(*)(B, D, I, B))fn)(a[0].b, a[1].d, a[2].i, a[3].b);
        return true;
    case 573:
        r->i = ((I(*)(B, D, I, P))fn)(a[0].b, a[1].d, a[2].i, a[3].p);
        return true;
    case 574:
        r->i = ((I(*)(B, D, D, I))fn)(a[0].b, a[1].d, a[2].d, a[3].i);
        return true;
    case 575:
        r->i = ((I(*)(B, D, D, D))fn)(a[0].b, a[1].d, a[2].d, a[3].d);
        return true;
    case 576:
        r->i = ((I(*)(B, D, D, B))fn)(a[0].b, a[1].d, a[2].d, a[3].b);
        return true;
    case 577:
        r->i = ((I(*)(B, D, D, P))fn)(a[0].b, a[1].d, a[2].d, a[3].p);
        return true;
    case 578:
        r->i = ((I(*)(B, D, B, I))fn)(a[0].b, a[1].d, a[2].b, a[3].i);
        return true;
    case 579:
        r->i = ((I(*)(B, D, B, D))fn)(a[0].b, a[1].d, a[2].b, a[3].d);
        return true;
    case 580:
        r->i = ((I(*)(B, D, B, B))fn)(a[0].b, a[1].d, a[2].b, a[3].b);
        return true;
    case 581:
        r->i = ((I(*)(B, D, B, P))fn)(a[0].b, a[1].d, a[2].b, a[3].p);
        return true;
    case 582:
        r->i = ((I(*)(B, D, P, I))fn)(a[0].b, a[1].d, a[2].p, a[3].i);
        return true;
    case 583:
        r->i = ((I(*)(B, D, P, D))fn)(a[0].b, a[1].d, a[2].p, a[3].d);
        return true;
    case 584:
        r->i = ((I(*)(B, D, P, B))fn)(a[0].b, a[1].d, a[2].p, a[3].b);
        return true;
    case 585:
        r->i = ((I(*)(B, D, P, P))fn)(a[0].b, a[1].d, a[2].p, a[3].p);
        return true;
    case 586:
        r->i = ((I(*)(B, B, I, I))fn)(a[0].b, a[1].b, a[2].i, a[3].i);
        return true;
    case 587:
        r->i = ((I(*)(B, B, I, D))fn)(a[0].b, a[1].b, a[2].i, a[3].d);
        return true;
    case 588:
        r->i = ((I(*)(B, B, I, B))fn)(a[0].b, a[1].b, a[2].i, a[3].b);
        return true;
    case 589:
        r->i = ((I(*)(B, B, I, P))fn)(a[0].b, a[1].b, a[2].i, a[3].p);
        return true;
    case 590:
        r->i = ((I(*)(B, B, D, I))fn)(a[0].b, a[1].b, a[2].d, a[3].i);
        return true;
    case 591:
        r->i = ((I(*)(B, B, D, D))fn)(a[0].b, a[1].b, a[2].d, a[3].d);
        return true;
    case 592:
        r->i = ((I(*)(B, B, D, B))fn)(a[0].b, a[1].b, a[2].d, a[3].b);
        return true;
    case 593:
        r->i = ((I(*)(B, B, D, P))fn)(a[0].b, a[1].b, a[2].d, a[3].p);
        return true;
    case 594:
        r->i = ((I(*)(B, B, B, I))fn)(a[0].b, a[1].b, a[2].b, a[3].i);
        return true;
    case 595:
        r->i = ((I(*)(B, B, B, D))fn)(a[0].b, a[1].b, a[2].b, a[3].d);
        return true;
    case 596:
        r->i = ((I(*)(B, B, B, B))fn)(a[0].b, a[1].b, a[2].b, a[3].b);
        return true;
    case 597:
        r->i = ((I(*)(B, B, B, P))fn)(a[0].b, a[1].b, a[2].b, a[3].p);
        return true;
    case 598:
        r->i = ((I(*)(B, B, P, I))fn)(a[0].b, a[1].b, a[2].p, a[3].i);
        return true;
    case 599:
        r->i = ((I(*)(B, B, P, D))fn)(a[0].b, a[1].b, a[2].p, a[3].d);
        return true;
    case 600:
        r->i = ((I(*)(B, B, P, B))fn)(a[0].b, a[1].b, a[2].p, a[3].b);
        return true;
    case 601:
        r->i = ((I(*)(B, B, P, P))fn)(a[0].b, a[1].b, a[2].p, a[3].p);
        return true;
    case 602:
        r->i = ((I(*)(B, P, I, I))fn)(a[0].b, a[1].p, a[2].i, a[3].i);
        return true;
    case 603:
        r->i = ((I(*)(B, P, I, D))fn)(a[0].b, a[1].p, a[2].i, a[3].d);
        return true;
    case 604:
        r->i = ((I(*)(B, P, I, B))fn)(a[0].b, a[1].p, a[2].i, a[3].b);
        return true;
    case 605:
        r->i = ((I(*)(B, P, I, P))fn)(a[0].b, a[1].p, a[2].i, a[3].p);
        return true;
    case 606:
        r->i = ((I(*)(B, P, D, I))fn)(a[0].b, a[1].p, a[2].d, a[3].i);
        return true;
    case 607:
        r->i = ((I(*)(B, P, D, D))fn)(a[0].b, a[1].p, a[2].d, a[3].d);
        return true;
    case 608:
        r->i = ((I(*)(B, P, D, B))fn)(a[0].b, a[1].p, a[2].d, a[3].b);
        return true;
    case 609:
        r->i = ((I(*)(B, P, D, P))fn)(a[0].b, a[1].p, a[2].d, a[3].p);
        return true;
    case 610:
        r->i = ((I(*)(B, P, B, I))fn)(a[0].b, a[1].p, a[2].b, a[3].i);
        return true;
    case 611:
        r->i = ((I(*)(B, P, B, D))fn)(a[0].b, a[1].p, a[2].b, a[3].d);
        return true;
    case 612:
        r->i = ((I(*)(B, P, B, B))fn)(a[0].b, a[1].p, a[2].b, a[3].b);
        return true;
    case 613:
        r->i = ((I(*)(B, P, B, P))fn)(a[0].b, a[1].p, a[2].b, a[3].p);
        return true;
    case 614:
        r->i = ((I(*)(B, P, P, I))fn)(a[0].b, a[1].p, a[2].p, a[3].i);
        return true;
    case 615:
        r->i = ((I(*)(B, P, P, D))fn)(a[0].b, a[1].p, a[2].p, a[3].d);
        return true;
    case 616:
        r->i = ((I(*)(B, P, P, B))fn)(a[0].b, a[1].p, a[2].p, a[3].b);
        return true;
    case 617:
        r->i = ((I(*)(B, P, P, P))fn)(a[0].b, a[1].p, a[2].p, a[3].p);
        return true;
    case 618:
        r->i = ((I(*)(P, I, I, I))fn)(a[0].p, a[1].i, a[2].i, a[3].i);
        return true;
    case 619:
        r->i = ((I(*)(P, I, I, D))fn)(a[0].p, a[1].i, a[2].i, a[3].d);
        return true;
    case 620:
        r->i = ((I(*)(P, I, I, B))fn)(a[0].p, a[1].i, a[2].i, a[3].b);
        return true;
    case 621:
        r->i = ((I(*)(P, I, I, P))fn)(a[0].p, a[1].i, a[2].i, a[3].p);
        return true;
    case 622:
        r->i = ((I(*)(P, I, D, I))fn)(a[0].p, a[1].i, a[2].d, a[3].i);
        return true;
    case 623:
        r->i = ((I(*)(P, I, D, D))fn)(a[0].p, a[1].i, a[2].d, a[3].d);
        return true;
    case 624:
        r->i = ((I(*)(P, I, D, B))fn)(a[0].p, a[1].i, a[2].d, a[3].b);
        return true;
    case 625:
        r->i = ((I(*)(P, I, D, P))fn)(a[0].p, a[1].i, a[2].d, a[3].p);
        return true;
    case 626:
        r->i = ((I(*)(P, I, B, I))fn)(a[0].p, a[1].i, a[2].b, a[3].i);
        return true;
    case 627:
        r->i = ((I(*)(P, I, B, D))fn)(a[0].p, a[1].i, a[2].b, a[3].d);
        return true;
    case 628:
        r->i = ((I(*)(P, I, B, B))fn)(a[0].p, a[1].i, a[2].b, a[3].b);
        return true;
    case 629:
        r->i = ((I(*)(P, I, B, P))fn)(a[0].p, a[1].i, a[2].b, a[3].p);
        return true;
    case 630:
        r->i = ((I(*)(P, I, P, I))fn)(a[0].p, a[1].i, a[2].p, a[3].i);
        return true;
    case 631:
        r->i = ((I(*)(P, I, P, D))fn)(a[0].p, a[1].i, a[2].p, a[3].d);
        return true;
    case 632:
        r->i = ((I(*)(P, I, P, B))fn)(a[0].p, a[1].i, a[2].p, a[3].b);
        return true;
    case 633:
        r->i = ((I(*)(P, I, P, P))fn)(a[0].p, a[1].i, a[2].p, a[3].p);
        return true;
    case 634:
        r->i = ((I(*)(P, D, I, I))fn)(a[0].p, a[1].d, a[2].i, a[3].i);
        return true;
    case 635:
        r->i = ((I(*)(P, D, I, D))fn)(a[0].p, a[1].d, a[2].i, a[3].d);
        return true;
    case 636:
        r->i = ((I(*)(P, D, I, B))fn)(a[0].p, a[1].d, a[2].i, a[3].b);
        return true;
    case 637:
        r->i = ((I(*)(P, D, I, P))fn)(a[0].p, a[1].d, a[2].i, a[3].p);
        return true;
    case 638:
        r->i = ((I(*)(P, D, D, I))fn)(a[0].p, a[1].d, a[2].d, a[3].i);
        return true;
    case 639:
        r->i = ((I(*)(P, D, D, D))fn)(a[0].p, a[1].d, a[2].d, a[3].d);
        return true;
    case 640:
        r->i = ((I(*)(P, D, D, B))fn)(a[0].p, a[1].d, a[2].d, a[3].b);
        return true;
    case 641:
        r->i = ((I(*)(P, D, D, P))fn)(a[0].p, a[1].d, a[2].d, a[3].p);
        return true;
    case 642:
        r->i = ((I(*)(P, D, B, I))fn)(a[0].p, a[1].d, a[2].b, a[3].i);
        return true;
    case 643:
        r->i = ((I(*)(P, D, B, D))fn)(a[0].p, a[1].d, a[2].b, a[3].d);
        return true;
    case 644:
        r->i = ((I(*)(P, D, B, B))fn)(a[0].p, a[1].d, a[2].b, a[3].b);
        return true;
    case 645:
        r->i = ((I(*)(P, D, B, P))fn)(a[0].p, a[1].d, a[2].b, a[3].p);
        return true;
    case 646:
        r->i = ((I(*)(P, D, P, I))fn)(a[0].p, a[1].d, a[2].p, a[3].i);
        return true;
    case 647:
        r->i = ((I(*)(P, D, P, D))fn)(a[0].p, a[1].d, a[2].p, a[3].d);
        return true;
    case 648:
        r->i = ((I(*)(P, D, P, B))fn)(a[0].p, a[1].d, a[2].p, a[3].b);
        return true;
    case 649:
        r->i = ((I(*)(P, D, P, P))fn)(a[0].p, a[1].d, a[2].p, a[3].p);
        return true;
    case 650:
        r->i = ((I(*)(P, B, I, I))fn)(a[0].p, a[1].b, a[2].i, a[3].i);
        return true;
    case 651:
        r->i = ((I(*)(P, B, I, D))fn)(a[0].p, a[1].b, a[2].i, a[3].d);
        return true;
    case 652:
        r->i = ((I(*)(P, B, I, B))fn)(a[0].p, a[1].b, a[2].i, a[3].b);
        return true;
    case 653:
        r->i = ((I(*)(P, B, I, P))fn)(a[0].p, a[1].b, a[2].i, a[3].p);
        return true;
    case 654:
        r->i = ((I(*)(P, B, D, I))fn)(a[0].p, a[1].b, a[2].d, a[3].i);
        return true;
    case 655:
        r->i = ((I(*)(P, B, D, D))fn)(a[0].p, a[1].b, a[2].d, a[3].d);
        return true;
    case 656:
        r->i = ((I(*)(P, B, D, B))fn)(a[0].p, a[1].b, a[2].d, a[3].b);
        return true;
    case 657:
        r->i = ((I(*)(P, B, D, P))fn)(a[0].p, a[1].b, a[2].d, a[3].p);
        return true;
    case 658:
        r->i = ((I(*)(P, B, B, I))fn)(a[0].p, a[1].b, a[2].b, a[3].i);
        return true;
    case 659:
        r->i = ((I(*)(P, B, B, D))fn)(a[0].p, a[1].b, a[2].b, a[3].d);
        return true;
    case 660:
        r->i = ((I(*)(P, B, B, B))fn)(a[0].p, a[1].b, a[2].b, a[3].b);
        return true;
    case 661:
        r->i = ((I(*)(P, B, B, P))fn)(a[0].p, a[1].b, a[2].b, a[3].p);
        return true;
    case 662:
        r->i = ((I(*)(P, B, P, I))fn)(a[0].p, a[1].b, a[2].p, a[3].i);
        return true;
    case 663:
        r->i = ((I(*)(P, B, P, D))fn)(a[0].p, a[1].b, a[2].p, a[3].d);
        return true;
    case 664:
        r->i = ((I(*)(P, B, P, B))fn)(a[0].p, a[1].b, a[2].p, a[3].b);
        return true;
    case 665:
        r->i = ((I(*)(P, B, P, P))fn)(a[0].p, a[1].b, a[2].p, a[3].p);
        return true;
    case 666:
        r->i = ((I(*)(P, P, I, I))fn)(a[0].p, a[1].p, a[2].i, a[3].i);
        return true;
    case 667:
        r->i = ((I(*)(P, P, I, D))fn)(a[0].p, a[1].p, a[2].i, a[3].d);
        return true;
    case 668:
        r->i = ((I(*)(P, P, I, B))fn)(a[0].p, a[1].p, a[2].i, a[3].b);
        return true;
    case 669:
        r->i = ((I(*)(P, P, I, P))fn)(a[0].p, a[1].p, a[2].i, a[3].p);
        return true;
    case 670:
        r->i = ((I(*)(P, P, D, I))fn)(a[0].p, a[1].p, a[2].d, a[3].i);
        return true;
    case 671:
        r->i = ((I(*)(P, P, D, D))fn)(a[0].p, a[1].p, a[2].d, a[3].d);
        return true;
    case 672:
        r->i = ((I(*)(P, P, D, B))fn)(a[0].p, a[1].p, a[2].d, a[3].b);
        return true;
    case 673:
        r->i = ((I(*)(P, P, D, P))fn)(a[0].p, a[1].p, a[2].d, a[3].p);
        return true;
    case 674:
        r->i = ((I(*)(P, P, B, I))fn)(a[0].p, a[1].p, a[2].b, a[3].i);
        return true;
    case 675:
        r->i = ((I(*)(P, P, B, D))fn)(a[0].p, a[1].p, a[2].b, a[3].d);
        return true;
    case 676:
        r->i = ((I(*)(P, P, B, B))fn)(a[0].p, a[1].p, a[2].b, a[3].b);
        return true;
    case 677:
        r->i = ((I(*)(P, P, B, P))fn)(a[0].p, a[1].p, a[2].b, a[3].p);
        return true;
    case 678:
        r->i = ((I(*)(P, P, P, I))fn)(a[0].p, a[1].p, a[2].p, a[3].i);
        return true;
    case 679:
        r->i = ((I(*)(P, P, P, D))fn)(a[0].p, a[1].p, a[2].p, a[3].d);
        return true;
    case 680:
        r->i = ((I(*)(P, P, P, B))fn)(a[0].p, a[1].p, a[2].p, a[3].b);
        return true;
    case 681:
        r->i = ((I(*)(P, P, P, P))fn)(a[0].p, a[1].p, a[2].p, a[3].p);
        return true;
    case 682:
        r->d = ((D(*)(void))fn)();
        return true;
    case 683:
        r->d = ((D(*)(I))fn)(a[0].i);
        return true;
    case 684:
        r->d = ((D(*)(D))fn)(a[0].d);
        return true;
    case 685:
        r->d = ((D(*)(B))fn)(a[0].b);
        return true;
    case 686:
        r->d = ((D(*)(P))fn)(a[0].p);
        return true;
    case 687:
        r->d = ((D(*)(I, I))fn)(a[0].i, a[1].i);
        return true;
    case 688:
        r->d = ((D(*)(I, D))fn)(a[0].i, a[1].d);
        return true;
    case 689:
        r->d = ((D(*)(I, B))fn)(a[0].i, a[1].b);
        return true;
    case 690:
        r->d = ((D(*)(I, P))fn)(a[0].i, a[1].p);
        return true;
    case 691:
        r->d = ((D(*)(D, I))fn)(a[0].d, a[1].i);
        return true;
    case 692:
        r->d = ((D(*)(D, D))fn)(a[0].d, a[1].d);
        return true;
    case 693:
        r->d = ((D(*)(D, B))fn)(a[0].d, a[1].b);
        return true;
    case 694:
        r->d = ((D(*)(D, P))fn)(a[0].d, a[1].p);
        return true;
    case 695:
        r->d = ((D(*)(B, I))fn)(a[0].b, a[1].i);
        return true;
    case 696:
        r->d = ((D(*)(B, D))fn)(a[0].b, a[1].d);
        return true;
    case 697:
        r->d = ((D(*)(B, B))fn)(a[0].b, a[1].b);
        return true;
    case 698:
        r->d = ((D(*)(B, P))fn)(a[0].b, a[1].p);
        return true;
    case 699:
        r->d = ((D(*)(P, I))fn)(a[0].p, a[1].i);
        return true;
    case 700:
        r->d = ((D(*)(P, D))fn)(a[0].p, a[1].d);
        return true;
    case 701:
        r->d = ((D(*)(P, B))fn)(a[0].p, a[1].b);
        return true;
    case 702:
        r->d = ((D(*)(P, P))fn)(a[0].p, a[1].p);
        return true;
    case 703:
        r->d = ((D(*)(I, I, I))fn)(a[0].i, a[1].i, a[2].i);
        return true;
    case 704:
        r->d = ((D(*)(I, I, D))fn)(a[0].i, a[1].i, a[2].d);
        return true;
    case 705:
        r->d = ((D(*)(I, I, B))fn)(a[0].i, a[1].i, a[2].b);
        return true;
    case 706:
        r->d = ((D(*)(I, I, P))fn)(a[0].i, a[1].i, a[2].p);
        return true;
    case 707:
        r->d = ((D(*)(I, D, I))fn)(a[0].i, a[1].d, a[2].i);
        return true;
    case 708:
        r->d = ((D(*)(I, D, D))fn)(a[0].i, a[1].d, a[2].d);
        return true;
    case 709:
        r->d = ((D(*)(I, D, B))fn)(a[0].i, a[1].d, a[2].b);
        return true;
    case 710:
        r->d = ((D(*)(I, D, P))fn)(a[0].i, a[1].d, a[2].p);
        return true;
    case 711:
        r->d = ((D(*)(I, B, I))fn)(a[0].i, a[1].b, a[2].i);
        return true;
    case 712:
        r->d = ((D(*)(I, B, D))fn)(a[0].i, a[1].b, a[2].d);
        return true;
    case 713:
        r->d = ((D(*)(I, B, B))fn)(a[0].i, a[1].b, a[2].b);
        return true;
    case 714:
        r->d = ((D(*)(I, B, P))fn)(a[0].i, a[1].b, a[2].p);
        return true;
    case 715:
        r->d = ((D(*)(I, P, I))fn)(a[0].i, a[1].p, a[2].i);
        return true;
    case 716:
        r->d = ((D(*)(I, P, D))fn)(a[0].i, a[1].p, a[2].d);
        return true;
    case 717:
        r->d = ((D(*)(I, P, B))fn)(a[0].i, a[1].p, a[2].b);
        return true;
    case 718:
        r->d = ((D(*)(I, P, P))fn)(a[0].i, a[1].p, a[2].p);
        return true;
    case 719:
        r->d = ((D(*)(D, I, I))fn)(a[0].d, a[1].i, a[2].i);
        return true;
    case 720:
        r->d = ((D(*)(D, I, D))fn)(a[0].d, a[1].i, a[2].d);
        return true;
    case 721:
        r->d = ((D(*)(D, I, B))fn)(a[0].d, a[1].i, a[2].b);
        return true;
    case 722:
        r->d = ((D(*)(D, I, P))fn)(a[0].d, a[1].i, a[2].p);
        return true;
    case 723:
        r->d = ((D(*)(D, D, I))fn)(a[0].d, a[1].d, a[2].i);
        return true;
    case 724:
        r->d = ((D(*)(D, D, D))fn)(a[0].d, a[1].d, a[2].d);
        return true;
    case 725:
        r->d = ((D(*)(D, D, B))fn)(a[0].d, a[1].d, a[2].b);
        return true;
    case 726:
        r->d = ((D(*)(D, D, P))fn)(a[0].d, a[1].d, a[2].p);
        return true;
    case 727:
        r->d = ((D(*)(D, B, I))fn)(a[0].d, a[1].b, a[2].i);
        return true;
    case 728:
        r->d = ((D(*)(D, B, D))fn)(a[0].d, a[1].b, a[2].d);
        return true;
    case 729:
        r->d = ((D(*)(D, B, B))fn)(a[0].d, a[1].b, a[2].b);
        return true;
    case 730:
        r->d = ((D(*)(D, B, P))fn)(a[0].d, a[1].b, a[2].p);
        return true;
    case 731:
        r->d = ((D(*)(D, P, I))fn)(a[0].d, a[1].p, a[2].i);
        return true;
    case 732:
        r->d = ((D(*)(D, P, D))fn)(a[0].d, a[1].p, a[2].d);
        return true;
    case 733:
        r->d = ((D(*)(D, P, B))fn)(a[0].d, a[1].p, a[2].b);
        return true;
    case 734:
        r->d = ((D(*)(D, P, P))fn)(a[0].d, a[1].p, a[2].p);
        return true;
    case 735:
        r->d = ((D(*)(B, I, I))fn)(a[0].b, a[1].i, a[2].i);
        return true;
    case 736:
        r->d = ((D(*)(B, I, D))fn)(a[0].b, a[1].i, a[2].d);
        return true;
    case 737:
        r->d = ((D(*)(B, I, B))fn)(a[0].b, a[1].i, a[2].b);
        return true;
    case 738:
        r->d = ((D(*)(B, I, P))fn)(a[0].b, a[1].i, a[2].p);
        return true;
    case 739:
        r->d = ((D(*)(B, D, I))fn)(a[0].b, a[1].d, a[2].i);
        return true;
    case 740:
        r->d = ((D(*)(B, D, D))fn)(a[0].b, a[1].d, a[2].d);
        return true;
    case 741:
        r->d = ((D(*)(B, D, B))fn)(a[0].b, a[1].d, a[2].b);
        return true;
    case 742:
        r->d = ((D(*)(B, D, P))fn)(a[0].b, a[1].d, a[2].p);
        return true;
    case 743:
        r->d = ((D(*)(B, B, I))fn)(a[0].b, a[1].b, a[2].i);
        return true;
    case 744:
        r->d = ((D(*)(B, B, D))fn)(a[0].b, a[1].b, a[2].d);
        return true;
    case 745:
        r->d = ((D(*)(B, B, B))fn)(a[0].b, a[1].b, a[2].b);
        return true;
    case 746:
        r->d = ((D(*)(B, B, P))fn)(a[0].b, a[1].b, a[2].p);
        return true;
    case 747:
        r->d = ((D(*)(B, P, I))fn)(a[0].b, a[1].p, a[2].i);
        return true;
    case 748:
        r->d = ((D(*)(B, P, D))fn)(a[0].b, a[1].p, a[2].d);
        return true;
    case 749:
        r->d = ((D(*)(B, P, B))fn)(a[0].b, a[1].p, a[2].b);
        return true;
    case 750:
        r->d = ((D(*)(B, P, P))fn)(a[0].b, a[1].p, a[2].p);
        return true;
    case 751:
        r->d = ((D(*)(P, I, I))fn)(a[0].p, a[1].i, a[2].i);
        return true;
    case 752:
        r->d = ((D(*)(P, I, D))fn)(a[0].p, a[1].i, a[2].d);
        return true;
    case 753:
        r->d = ((D(*)(P, I, B))fn)(a[0].p, a[1].i, a[2].b);
        return true;
    case 754:
        r->d = ((D(*)(P, I, P))fn)(a[0].p, a[1].i, a[2].p);
        return true;
    case 755:
        r->d = ((D(*)(P, D, I))fn)(a[0].p, a[1].d, a[2].i);
        return true;
    case 756:
        r->d = ((D(*)(P, D, D))fn)(a[0].p, a[1].d, a[2].d);
        return true;
    case 757:
        r->d = ((D(*)(P, D, B))fn)(a[0].p, a[1].d, a[2].b);
        return true;
    case 758:
        r->d = ((D(*)(P, D, P))fn)(a[0].p, a[1].d, a[2].p);
        return true;
    case 759:
        r->d = ((D(*)(P, B, I))fn)(a[0].p, a[1].b, a[2].i);
        return true;
    case 760:
        r->d = ((D(*)(P, B, D))fn)(a[0].p, a[1].b, a[2].d);
        return true;
    case 761:
        r->d = ((D(*)(P, B, B))fn)(a[0].p, a[1].b, a[2].b);
        return true;
    case 762:
        r->d = ((D(*)(P, B, P))fn)(a[0].p, a[1].b, a[2].p);
        return true;
    case 763:
        r->d = ((D(*)(P, P, I))fn)(a[0].p, a[1].p, a[2].i);
        return true;
    case 764:
        r->d = ((D(*)(P, P, D))fn)(a[0].p, a[1].p, a[2].d);
        return true;
    case 765:
        r->d = ((D(*)(P, P, B))fn)(a[0].p, a[1].p, a[2].b);
        return true;
    case 766:
        r->d = ((D(*)(P, P, P))fn)(a[0].p, a[1].p, a[2].p);
        return true;
    case 767:
        r->d = ((D(*)(I, I, I, I))fn)(a[0].i, a[1].i, a[2].i, a[3].i);
        return true;
    case 768:
        r->d = ((D(*)(I, I, I, D))fn)(a[0].i, a[1].i, a[2].i, a[3].d);
        return true;
    case 769:
        r->d = ((D(*)(I, I, I, B))fn)(a[0].i, a[1].i, a[2].i, a[3].b);
        return true;
    case 770:
        r->d = ((D(*)(I, I, I, P))fn)(a[0].i, a[1].i, a[2].i, a[3].p);
        return true;
    case 771:
        r->d = ((D(*)(I, I, D, I))fn)(a[0].i, a[1].i, a[2].d, a[3].i);
        return true;
    case 772:
        r->d = ((D(*)(I, I, D, D))fn)(a[0].i, a[1].i, a[2].d, a[3].d);
        return true;
    case 773:
        r->d = ((D(*)(I, I, D, B))fn)(a[0].i, a[1].i, a[2].d, a[3].b);
        return true;
    case 774:
        r->d = ((D(*)(I, I, D, P))fn)(a[0].i, a[1].i, a[2].d, a[3].p);
        return true;
    case 775:
        r->d = ((D(*)(I, I, B, I))fn)(a[0].i, a[1].i, a[2].b, a[3].i);
        return true;
    case 776:
        r->d = ((D(*)(I, I, B, D))fn)(a[0].i, a[1].i, a[2].b, a[3].d);
        return true;
    case 777:
        r->d = ((D(*)(I, I, B, B))fn)(a[0].i, a[1].i, a[2].b, a[3].b);
        return true;
    case 778:
        r->d = ((D(*)(I, I, B, P))fn)(a[0].i, a[1].i, a[2].b, a[3].p);
        return true;
    case 779:
        r->d = ((D(*)(I, I, P, I))fn)(a[0].i, a[1].i, a[2].p, a[3].i);
        return true;
    case 780:
        r->d = ((D(*)(I, I, P, D))fn)(a[0].i, a[1].i, a[2].p, a[3].d);
        return true;
    case 781:
        r->d = ((D(*)(I, I, P, B))fn)(a[0].i, a[1].i, a[2].p, a[3].b);
        return true;
    case 782:
        r->d = ((D(*)(I, I, P, P))fn)(a[0].i, a[1].i, a[2].p, a[3].p);
        return true;
    case 783:
        r->d = ((D(*)(I, D, I, I))fn)(a[0].i, a[1].d, a[2].i, a[3].i);
        return true;
    case 784:
        r->d = ((D(*)(I, D, I, D))fn)(a[0].i, a[1].d, a[2].i, a[3].d);
        return true;
    case 785:
        r->d = ((D(*)(I, D, I, B))fn)(a[0].i, a[1].d, a[2].i, a[3].b);
        return true;
    case 786:
        r->d = ((D(*)(I, D, I, P))fn)(a[0].i, a[1].d, a[2].i, a[3].p);
        return true;
    case 787:
        r->d = ((D(*)(I, D, D, I))fn)(a[0].i, a[1].d, a[2].d, a[3].i);
        return true;
    case 788:
        r->d = ((D(*)(I, D, D, D))fn)(a[0].i, a[1].d, a[2].d, a[3].d);
        return true;
    case 789:
        r->d = ((D(*)(I, D, D, B))fn)(a[0].i, a[1].d, a[2].d, a[3].b);
        return true;
    case 790:
        r->d = ((D(*)(I, D, D, P))fn)(a[0].i, a[1].d, a[2].d, a[3].p);
        return true;
    case 791:
        r->d = ((D(*)(I, D, B, I))fn)(a[0].i, a[1].d, a[2].b, a[3].i);
        return true;
    case 792:
        r->d = ((D(*)(I, D, B, D))fn)(a[0].i, a[1].d, a[2].b, a[3].d);
        return true;
    case 793:
        r->d = ((D(*)(I, D, B, B))fn)(a[0].i, a[1].d, a[2].b, a[3].b);
        return true;
    case 794:
        r->d = ((D(*)(I, D, B, P))fn)(a[0].i, a[1].d, a[2].b, a[3].p);
        return true;
    case 795:
        r->d = ((D(*)(I, D, P, I))fn)(a[0].i, a[1].d, a[2].p, a[3].i);
        return true;
    case 796:
        r->d = ((D(*)(I, D, P, D))fn)(a[0].i, a[1].d, a[2].p, a[3].d);
        return true;
    case 797:
        r->d = ((D(*)(I, D, P, B))fn)(a[0].i, a[1].d, a[2].p, a[3].b);
        return true;
    case 798:
        r->d = ((D(*)(I, D, P, P))fn)(a[0].i, a[1].d, a[2].p, a[3].p);
        return true;
    case 799:
        r->d = ((D(*)(I, B, I, I))fn)(a[0].i, a[1].b, a[2].i, a[3].i);
        return true;
    case 800:
        r->d = ((D(*)(I, B, I, D))fn)(a[0].i, a[1].b, a[2].i, a[3].d);
        return true;
    case 801:
        r->d = ((D(*)(I, B, I, B))fn)(a[0].i, a[1].b, a[2].i, a[3].b);
        return true;
    case 802:
        r->d = ((D(*)(I, B, I, P))fn)(a[0].i, a[1].b, a[2].i, a[3].p);
        return true;
    case 803:
        r->d = ((D(*)(I, B, D, I))fn)(a[0].i, a[1].b, a[2].d, a[3].i);
        return true;
    case 804:
        r->d = ((D(*)(I, B, D, D))fn)(a[0].i, a[1].b, a[2].d, a[3].d);
        return true;
    case 805:
        r->d = ((D(*)(I, B, D, B))fn)(a[0].i, a[1].b, a[2].d, a[3].b);
        return true;
    case 806:
        r->d = ((D(*)(I, B, D, P))fn)(a[0].i, a[1].b, a[2].d, a[3].p);
        return true;
    case 807:
        r->d = ((D(*)(I, B, B, I))fn)(a[0].i, a[1].b, a[2].b, a[3].i);
        return true;
    case 808:
        r->d = ((D(*)(I, B, B, D))fn)(a[0].i, a[1].b, a[2].b, a[3].d);
        return true;
    case 809:
        r->d = ((D(*)(I, B, B, B))fn)(a[0].i, a[1].b, a[2].b, a[3].b);
        return true;
    case 810:
        r->d = ((D(*)(I, B, B, P))fn)(a[0].i, a[1].b, a[2].b, a[3].p);
        return true;
    case 811:
        r->d = ((D(*)(I, B, P, I))fn)(a[0].i, a[1].b, a[2].p, a[3].i);
        return true;
    case 812:
        r->d = ((D(*)(I, B, P, D))fn)(a[0].i, a[1].b, a[2].p, a[3].d);
        return true;
    case 813:
        r->d = ((D(*)(I, B, P, B))fn)(a[0].i, a[1].b, a[2].p, a[3].b);
        return true;
    case 814:
        r->d = ((D(*)(I, B, P, P))fn)(a[0].i, a[1].b, a[2].p, a[3].p);
        return true;
    case 815:
        r->d = ((D(*)(I, P, I, I))fn)(a[0].i, a[1].p, a[2].i, a[3].i);
        return true;
    case 816:
        r->d = ((D(*)(I, P, I, D))fn)(a[0].i, a[1].p, a[2].i, a[3].d);
        return true;
    case 817:
        r->d = ((D(*)(I, P, I, B))fn)(a[0].i, a[1].p, a[2].i, a[3].b);
        return true;
    case 818:
        r->d = ((D(*)(I, P, I, P))fn)(a[0].i, a[1].p, a[2].i, a[3].p);
        return true;
    case 819:
        r->d = ((D(*)(I, P, D, I))fn)(a[0].i, a[1].p, a[2].d, a[3].i);
        return true;
    case 820:
        r->d = ((D(*)(I, P, D, D))fn)(a[0].i, a[1].p, a[2].d, a[3].d);
        return true;
    case 821:
        r->d = ((D(*)(I, P, D, B))fn)(a[0].i, a[1].p, a[2].d, a[3].b);
        return true;
    case 822:
        r->d = ((D(*)(I, P, D, P))fn)(a[0].i, a[1].p, a[2].d, a[3].p);
        return true;
    case 823:
        r->d = ((D(*)(I, P, B, I))fn)(a[0].i, a[1].p, a[2].b, a[3].i);
        return true;
    case 824:
        r->d = ((D(*)(I, P, B, D))fn)(a[0].i, a[1].p, a[2].b, a[3].d);
        return true;
    case 825:
        r->d = ((D(*)(I, P, B, B))fn)(a[0].i, a[1].p, a[2].b, a[3].b);
        return true;
    case 826:
        r->d = ((D(*)(I, P, B, P))fn)(a[0].i, a[1].p, a[2].b, a[3].p);
        return true;
    case 827:
        r->d = ((D(*)(I, P, P, I))fn)(a[0].i, a[1].p, a[2].p, a[3].i);
        return true;
    case 828:
        r->d = ((D(*)(I, P, P, D))fn)(a[0].i, a[1].p, a[2].p, a[3].d);
        return true;
    case 829:
        r->d = ((D(*)(I, P, P, B))fn)(a[0].i, a[1].p, a[2].p, a[3].b);
        return true;
    case 830:
        r->d = ((D(*)(I, P, P, P))fn)(a[0].i, a[1].p, a[2].p, a[3].p);
        return true;
    case 831:
        r->d = ((D(*)(D, I, I, I))fn)(a[0].d, a[1].i, a[2].i, a[3].i);
        return true;
    case 832:
        r->d = ((D(*)(D, I, I, D))fn)(a[0].d, a[1].i, a[2].i, a[3].d);
        return true;
    case 833:
        r->d = ((D(*)(D, I, I, B))fn)(a[0].d, a[1].i, a[2].i, a[3].b);
        return true;
    case 834:
        r->d = ((D(*)(D, I, I, P))fn)(a[0].d, a[1].i, a[2].i, a[3].p);
        return true;
    case 835:
        r->d = ((D(*)(D, I, D, I))fn)(a[0].d, a[1].i, a[2].d, a[3].i);
        return true;
    case 836:
        r->d = ((D(*)(D, I, D, D))fn)(a[0].d, a[1].i, a[2].d, a[3].d);
        return true;
    case 837:
        r->d = ((D(*)(D, I, D, B))fn)(a[0].d, a[1].i, a[2].d, a[3].b);
        return true;
    case 838:
        r->d = ((D(*)(D, I, D, P))fn)(a[0].d, a[1].i, a[2].d, a[3].p);
        return true;
    case 839:
        r->d = ((D(*)(D, I, B, I))fn)(a[0].d, a[1].i, a[2].b, a[3].i);
        return true;
    case 840:
        r->d = ((D(*)(D, I, B, D))fn)(a[0].d, a[1].i, a[2].b, a[3].d);
        return true;
    case 841:
        r->d = ((D(*)(D, I, B, B))fn)(a[0].d, a[1].i, a[2].b, a[3].b);
        return true;
    case 842:
        r->d = ((D(*)(D, I, B, P))fn)(a[0].d, a[1].i, a[2].b, a[3].p);
        return true;
    case 843:
        r->d = ((D(*)(D, I, P, I))fn)(a[0].d, a[1].i, a[2].p, a[3].i);
        return true;
    case 844:
        r->d = ((D(*)(D, I, P, D))fn)(a[0].d, a[1].i, a[2].p, a[3].d);
        return true;
    case 845:
        r->d = ((D(*)(D, I, P, B))fn)(a[0].d, a[1].i, a[2].p, a[3].b);
        return true;
    case 846:
        r->d = ((D(*)(D, I, P, P))fn)(a[0].d, a[1].i, a[2].p, a[3].p);
        return true;
    case 847:
        r->d = ((D(*)(D, D, I, I))fn)(a[0].d, a[1].d, a[2].i, a[3].i);
        return true;
    case 848:
        r->d = ((D(*)(D, D, I, D))fn)(a[0].d, a[1].d, a[2].i, a[3].d);
        return true;
    case 849:
        r->d = ((D(*)(D, D, I, B))fn)(a[0].d, a[1].d, a[2].i, a[3].b);
        return true;
    case 850:
        r->d = ((D(*)(D, D, I, P))fn)(a[0].d, a[1].d, a[2].i, a[3].p);
        return true;
    case 851:
        r->d = ((D(*)(D, D, D, I))fn)(a[0].d, a[1].d, a[2].d, a[3].i);
        return true;
    case 852:
        r->d = ((D(*)(D, D, D, D))fn)(a[0].d, a[1].d, a[2].d, a[3].d);
        return true;
    case 853:
        r->d = ((D(*)(D, D, D, B))fn)(a[0].d, a[1].d, a[2].d, a[3].b);
        return true;
    case 854:
        r->d = ((D(*)(D, D, D, P))fn)(a[0].d, a[1].d, a[2].d, a[3].p);
        return true;
    case 855:
        r->d = ((D(*)(D, D, B, I))fn)(a[0].d, a[1].d, a[2].b, a[3].i);
        return true;
    case 856:
        r->d = ((D(*)(D, D, B, D))fn)(a[0].d, a[1].d, a[2].b, a[3].d);
        return true;
    case 857:
        r->d = ((D(*)(D, D, B, B))fn)(a[0].d, a[1].d, a[2].b, a[3].b);
        return true;
    case 858:
        r->d = ((D(*)(D, D, B, P))fn)(a[0].d, a[1].d, a[2].b, a[3].p);
        return true;
    case 859:
        r->d = ((D(*)(D, D, P, I))fn)(a[0].d, a[1].d, a[2].p, a[3].i);
        return true;
    case 860:
        r->d = ((D(*)(D, D, P, D))fn)(a[0].d, a[1].d, a[2].p, a[3].d);
        return true;
    case 861:
        r->d = ((D(*)(D, D, P, B))fn)(a[0].d, a[1].d, a[2].p, a[3].b);
        return true;
    case 862:
        r->d = ((D(*)(D, D, P, P))fn)(a[0].d, a[1].d, a[2].p, a[3].p);
        return true;
    case 863:
        r->d = ((D(*)(D, B, I, I))fn)(a[0].d, a[1].b, a[2].i, a[3].i);
        return true;
    case 864:
        r->d = ((D(*)(D, B, I, D))fn)(a[0].d, a[1].b, a[2].i, a[3].d);
        return true;
    case 865:
        r->d = ((D(*)(D, B, I, B))fn)(a[0].d, a[1].b, a[2].i, a[3].b);
        return true;
    case 866:
        r->d = ((D(*)(D, B, I, P))fn)(a[0].d, a[1].b, a[2].i, a[3].p);
        return true;
    case 867:
        r->d = ((D(*)(D, B, D, I))fn)(a[0].d, a[1].b, a[2].d, a[3].i);
        return true;
    case 868:
        r->d = ((D(*)(D, B, D, D))fn)(a[0].d, a[1].b, a[2].d, a[3].d);
        return true;
    case 869:
        r->d = ((D(*)(D, B, D, B))fn)(a[0].d, a[1].b, a[2].d, a[3].b);
        return true;
    case 870:
        r->d = ((D(*)(D, B, D, P))fn)(a[0].d, a[1].b, a[2].d, a[3].p);
        return true;
    case 871:
        r->d = ((D(*)(D, B, B, I))fn)(a[0].d, a[1].b, a[2].b, a[3].i);
        return true;
    case 872:
        r->d = ((D(*)(D, B, B, D))fn)(a[0].d, a[1].b, a[2].b, a[3].d);
        return true;
    case 873:
        r->d = ((D(*)(D, B, B, B))fn)(a[0].d, a[1].b, a[2].b, a[3].b);
        return true;
    case 874:
        r->d = ((D(*)(D, B, B, P))fn)(a[0].d, a[1].b, a[2].b, a[3].p);
        return true;
    case 875:
        r->d = ((D(*)(D, B, P, I))fn)(a[0].d, a[1].b, a[2].p, a[3].i);
        return true;
    case 876:
        r->d = ((D(*)(D, B, P, D))fn)(a[0].d, a[1].b, a[2].p, a[3].d);
        return true;
    case 877:
        r->d = ((D(*)(D, B, P, B))fn)(a[0].d, a[1].b, a[2].p, a[3].b);
        return true;
    case 878:
        r->d = ((D(*)(D, B, P, P))fn)(a[0].d, a[1].b, a[2].p, a[3].p);
        return true;
    case 879:
        r->d = ((D(*)(D, P, I, I))fn)(a[0].d, a[1].p, a[2].i, a[3].i);
        return true;
    case 880:
        r->d = ((D(*)(D, P, I, D))fn)(a[0].d, a[1].p, a[2].i, a[3].d);
        return true;
    case 881:
        r->d = ((D(*)(D, P, I, B))fn)(a[0].d, a[1].p, a[2].i, a[3].b);
        return true;
    case 882:
        r->d = ((D(*)(D, P, I, P))fn)(a[0].d, a[1].p, a[2].i, a[3].p);
        return true;
    case 883:
        r->d = ((D(*)(D, P, D, I))fn)(a[0].d, a[1].p, a[2].d, a[3].i);
        return true;
    case 884:
        r->d = ((D(*)(D, P, D, D))fn)(a[0].d, a[1].p, a[2].d, a[3].d);
        return true;
    case 885:
        r->d = ((D(*)(D, P, D, B))fn)(a[0].d, a[1].p, a[2].d, a[3].b);
        return true;
    case 886:
        r->d = ((D(*)(D, P, D, P))fn)(a[0].d, a[1].p, a[2].d, a[3].p);
        return true;
    case 887:
        r->d = ((D(*)(D, P, B, I))fn)(a[0].d, a[1].p, a[2].b, a[3].i);
        return true;
    case 888:
        r->d = ((D(*)(D, P, B, D))fn)(a[0].d, a[1].p, a[2].b, a[3].d);
        return true;
    case 889:
        r->d = ((D(*)(D, P, B, B))fn)(a[0].d, a[1].p, a[2].b, a[3].b);
        return true;
    case 890:
        r->d = ((D(*)(D, P, B, P))fn)(a[0].d, a[1].p, a[2].b, a[3].p);
        return true;
    case 891:
        r->d = ((D(*)(D, P, P, I))fn)(a[0].d, a[1].p, a[2].p, a[3].i);
        return true;
    case 892:
        r->d = ((D(*)(D, P, P, D))fn)(a[0].d, a[1].p, a[2].p, a[3].d);
        return true;
    case 893:
        r->d = ((D(*)(D, P, P, B))fn)(a[0].d, a[1].p, a[2].p, a[3].b);
        return true;
    case 894:
        r->d = ((D(*)(D, P, P, P))fn)(a[0].d, a[1].p, a[2].p, a[3].p);
        return true;
    case 895:
        r->d = ((D(*)(B, I, I, I))fn)(a[0].b, a[1].i, a[2].i, a[3].i);
        return true;
    case 896:
        r->d = ((D(*)(B, I, I, D))fn)(a[0].b, a[1].i, a[2].i, a[3].d);
        return true;
    case 897:
        r->d = ((D(*)(B, I, I, B))fn)(a[0].b, a[1].i, a[2].i, a[3].b);
        return true;
    case 898:
        r->d = ((D(*)(B, I, I, P))fn)(a[0].b, a[1].i, a[2].i, a[3].p);
        return true;
    case 899:
        r->d = ((D(*)(B, I, D, I))fn)(a[0].b, a[1].i, a[2].d, a[3].i);
        return true;
    case 900:
        r->d = ((D(*)(B, I, D, D))fn)(a[0].b, a[1].i, a[2].d, a[3].d);
        return true;
    case 901:
        r->d = ((D(*)(B, I, D, B))fn)(a[0].b, a[1].i, a[2].d, a[3].b);
        return true;
    case 902:
        r->d = ((D(*)(B, I, D, P))fn)(a[0].b, a[1].i, a[2].d, a[3].p);
        return true;
    case 903:
        r->d = ((D(*)(B, I, B, I))fn)(a[0].b, a[1].i, a[2].b, a[3].i);
        return true;
    case 904:
        r->d = ((D(*)(B, I, B, D))fn)(a[0].b, a[1].i, a[2].b, a[3].d);
        return true;
    case 905:
        r->d = ((D(*)(B, I, B, B))fn)(a[0].b, a[1].i, a[2].b, a[3].b);
        return true;
    case 906:
        r->d = ((D(*)(B, I, B, P))fn)(a[0].b, a[1].i, a[2].b, a[3].p);
        return true;
    case 907:
        r->d = ((D(*)(B, I, P, I))fn)(a[0].b, a[1].i, a[2].p, a[3].i);
        return true;
    case 908:
        r->d = ((D(*)(B, I, P, D))fn)(a[0].b, a[1].i, a[2].p, a[3].d);
        return true;
    case 909:
        r->d = ((D(*)(B, I, P, B))fn)(a[0].b, a[1].i, a[2].p, a[3].b);
        return true;
    case 910:
        r->d = ((D(*)(B, I, P, P))fn)(a[0].b, a[1].i, a[2].p, a[3].p);
        return true;
    case 911:
        r->d = ((D(*)(B, D, I, I))fn)(a[0].b, a[1].d, a[2].i, a[3].i);
        return true;
    case 912:
        r->d = ((D(*)(B, D, I, D))fn)(a[0].b, a[1].d, a[2].i, a[3].d);
        return true;
    case 913:
        r->d = ((D(*)(B, D, I, B))fn)(a[0].b, a[1].d, a[2].i, a[3].b);
        return true;
    case 914:
        r->d = ((D(*)(B, D, I, P))fn)(a[0].b, a[1].d, a[2].i, a[3].p);
        return true;
    case 915:
        r->d = ((D(*)(B, D, D, I))fn)(a[0].b, a[1].d, a[2].d, a[3].i);
        return true;
    case 916:
        r->d = ((D(*)(B, D, D, D))fn)(a[0].b, a[1].d, a[2].d, a[3].d);
        return true;
    case 917:
        r->d = ((D(*)(B, D, D, B))fn)(a[0].b, a[1].d, a[2].d, a[3].b);
        return true;
    case 918:
        r->d = ((D(*)(B, D, D, P))fn)(a[0].b, a[1].d, a[2].d, a[3].p);
        return true;
    case 919:
        r->d = ((D(*)(B, D, B, I))fn)(a[0].b, a[1].d, a[2].b, a[3].i);
        return true;
    case 920:
        r->d = ((D(*)(B, D, B, D))fn)(a[0].b, a[1].d, a[2].b, a[3].d);
        return true;
    case 921:
        r->d = ((D(*)(B, D, B, B))fn)(a[0].b, a[1].d, a[2].b, a[3].b);
        return true;
    case 922:
        r->d = ((D(*)(B, D, B, P))fn)(a[0].b, a[1].d, a[2].b, a[3].p);
        return true;
    case 923:
        r->d = ((D(*)(B, D, P, I))fn)(a[0].b, a[1].d, a[2].p, a[3].i);
        return true;
    case 924:
        r->d = ((D(*)(B, D, P, D))fn)(a[0].b, a[1].d, a[2].p, a[3].d);
        return true;
    case 925:
        r->d = ((D(*)(B, D, P, B))fn)(a[0].b, a[1].d, a[2].p, a[3].b);
        return true;
    case 926:
        r->d = ((D(*)(B, D, P, P))fn)(a[0].b, a[1].d, a[2].p, a[3].p);
        return true;
    case 927:
        r->d = ((D(*)(B, B, I, I))fn)(a[0].b, a[1].b, a[2].i, a[3].i);
        return true;
    case 928:
        r->d = ((D(*)(B, B, I, D))fn)(a[0].b, a[1].b, a[2].i, a[3].d);
        return true;
    case 929:
        r->d = ((D(*)(B, B, I, B))fn)(a[0].b, a[1].b, a[2].i, a[3].b);
        return true;
    case 930:
        r->d = ((D(*)(B, B, I, P))fn)(a[0].b, a[1].b, a[2].i, a[3].p);
        return true;
    case 931:
        r->d = ((D(*)(B, B, D, I))fn)(a[0].b, a[1].b, a[2].d, a[3].i);
        return true;
    case 932:
        r->d = ((D(*)(B, B, D, D))fn)(a[0].b, a[1].b, a[2].d, a[3].d);
        return true;
    case 933:
        r->d = ((D(*)(B, B, D, B))fn)(a[0].b, a[1].b, a[2].d, a[3].b);
        return true;
    case 934:
        r->d = ((D(*)(B, B, D, P))fn)(a[0].b, a[1].b, a[2].d, a[3].p);
        return true;
    case 935:
        r->d = ((D(*)(B, B, B, I))fn)(a[0].b, a[1].b, a[2].b, a[3].i);
        return true;
    case 936:
        r->d = ((D(*)(B, B, B, D))fn)(a[0].b, a[1].b, a[2].b, a[3].d);
        return true;
    case 937:
        r->d = ((D(*)(B, B, B, B))fn)(a[0].b, a[1].b, a[2].b, a[3].b);
        return true;
    case 938:
        r->d = ((D(*)(B, B, B, P))fn)(a[0].b, a[1].b, a[2].b, a[3].p);
        return true;
    case 939:
        r->d = ((D(*)(B, B, P, I))fn)(a[0].b, a[1].b, a[2].p, a[3].i);
        return true;
    case 940:
        r->d = ((D(*)(B, B, P, D))fn)(a[0].b, a[1].b, a[2].p, a[3].d);
        return true;
    case 941:
        r->d = ((D(*)(B, B, P, B))fn)(a[0].b, a[1].b, a[2].p, a[3].b);
        return true;
    case 942:
        r->d = ((D(*)(B, B, P, P))fn)(a[0].b, a[1].b, a[2].p, a[3].p);
        return true;
    case 943:
        r->d = ((D(*)(B, P, I, I))fn)(a[0].b, a[1].p, a[2].i, a[3].i);
        return true;
    case 944:
        r->d = ((D(*)(B, P, I, D))fn)(a[0].b, a[1].p, a[2].i, a[3].d);
        return true;
    case 945:
        r->d = ((D(*)(B, P, I, B))fn)(a[0].b, a[1].p, a[2].i, a[3].b);
        return true;
    case 946:
        r->d = ((D(*)(B, P, I, P))fn)(a[0].b, a[1].p, a[2].i, a[3].p);
        return true;
    case 947:
        r->d = ((D(*)(B, P, D, I))fn)(a[0].b, a[1].p, a[2].d, a[3].i);
        return true;
    case 948:
        r->d = ((D(*)(B, P, D, D))fn)(a[0].b, a[1].p, a[2].d, a[3].d);
        return true;
    case 949:
        r->d = ((D(*)(B, P, D, B))fn)(a[0].b, a[1].p, a[2].d, a[3].b);
        return true;
    case 950:
        r->d = ((D(*)(B, P, D, P))fn)(a[0].b, a[1].p, a[2].d, a[3].p);
        return true;
    case 951:
        r->d = ((D(*)(B, P, B, I))fn)(a[0].b, a[1].p, a[2].b, a[3].i);
        return true;
    case 952:
        r->d = ((D(*)(B, P, B, D))fn)(a[0].b, a[1].p, a[2].b, a[3].d);
        return true;
    case 953:
        r->d = ((D(*)(B, P, B, B))fn)(a[0].b, a[1].p, a[2].b, a[3].b);
        return true;
    case 954:
        r->d = ((D(*)(B, P, B, P))fn)(a[0].b, a[1].p, a[2].b, a[3].p);
        return true;
    case 955:
        r->d = ((D(*)(B, P, P, I))fn)(a[0].b, a[1].p, a[2].p, a[3].i);
        return true;
    case 956:
        r->d = ((D(*)(B, P, P, D))fn)(a[0].b, a[1].p, a[2].p, a[3].d);
        return true;
    case 957:
        r->d = ((D(*)(B, P, P, B))fn)(a[0].b, a[1].p, a[2].p, a[3].b);
        return true;
    case 958:
        r->d = ((D(*)(B, P, P, P))fn)(a[0].b, a[1].p, a[2].p, a[3].p);
        return true;
    case 959:
        r->d = ((D(*)(P, I, I, I))fn)(a[0].p, a[1].i, a[2].i, a[3].i);
        return true;
    case 960:
        r->d = ((D(*)(P, I, I, D))fn)(a[0].p, a[1].i, a[2].i, a[3].d);
        return true;
    case 961:
        r->d = ((D(*)(P, I, I, B))fn)(a[0].p, a[1].i, a[2].i, a[3].b);
        return true;
    case 962:
        r->d = ((D(*)(P, I, I, P))fn)(a[0].p, a[1].i, a[2].i, a[3].p);
        return true;
    case 963:
        r->d = ((D(*)(P, I, D, I))fn)(a[0].p, a[1].i, a[2].d, a[3].i);
        return true;
    case 964:
        r->d = ((D(*)(P, I, D, D))fn)(a[0].p, a[1].i, a[2].d, a[3].d);
        return true;
    case 965:
        r->d = ((D(*)(P, I, D, B))fn)(a[0].p, a[1].i, a[2].d, a[3].b);
        return true;
    case 966:
        r->d = ((D(*)(P, I, D, P))fn)(a[0].p, a[1].i, a[2].d, a[3].p);
        return true;
    case 967:
        r->d = ((D(*)(P, I, B, I))fn)(a[0].p, a[1].i, a[2].b, a[3].i);
        return true;
    case 968:
        r->d = ((D(*)(P, I, B, D))fn)(a[0].p, a[1].i, a[2].b, a[3].d);
        return true;
    case 969:
        r->d = ((D(*)(P, I, B, B))fn)(a[0].p, a[1].i, a[2].b, a[3].b);
        return true;
    case 970:
        r->d = ((D(*)(P, I, B, P))fn)(a[0].p, a[1].i, a[2].b, a[3].p);
        return true;
    case 971:
        r->d = ((D(*)(P, I, P, I))fn)(a[0].p, a[1].i, a[2].p, a[3].i);
        return true;
    case 972:
        r->d = ((D(*)(P, I, P, D))fn)(a[0].p, a[1].i, a[2].p, a[3].d);
        return true;
    case 973:
        r->d = ((D(*)(P, I, P, B))fn)(a[0].p, a[1].i, a[2].p, a[3].b);
        return true;
    case 974:
        r->d = ((D(*)(P, I, P, P))fn)(a[0].p, a[1].i, a[2].p, a[3].p);
        return true;
    case 975:
        r->d = ((D(*)(P, D, I, I))fn)(a[0].p, a[1].d, a[2].i, a[3].i);
        return true;
    case 976:
        r->d = ((D(*)(P, D, I, D))fn)(a[0].p, a[1].d, a[2].i, a[3].d);
        return true;
    case 977:
        r->d = ((D(*)(P, D, I, B))fn)(a[0].p, a[1].d, a[2].i, a[3].b);
        return true;
    case 978:
        r->d = ((D(*)(P, D, I, P))fn)(a[0].p, a[1].d, a[2].i, a[3].p);
        return true;
    case 979:
        r->d = ((D(*)(P, D, D, I))fn)(a[0].p, a[1].d, a[2].d, a[3].i);
        return true;
    case 980:
        r->d = ((D(*)(P, D, D, D))fn)(a[0].p, a[1].d, a[2].d, a[3].d);
        return true;
    case 981:
        r->d = ((D(*)(P, D, D, B))fn)(a[0].p, a[1].d, a[2].d, a[3].b);
        return true;
    case 982:
        r->d = ((D(*)(P, D, D, P))fn)(a[0].p, a[1].d, a[2].d, a[3].p);
        return true;
    case 983:
        r->d = ((D(*)(P, D, B, I))fn)(a[0].p, a[1].d, a[2].b, a[3].i);
        return true;
    case 984:
        r->d = ((D(*)(P, D, B, D))fn)(a[0].p, a[1].d, a[2].b, a[3].d);
        return true;
    case 985:
        r->d = ((D(*)(P, D, B, B))fn)(a[0].p, a[1].d, a[2].b, a[3].b);
        return true;
    case 986:
        r->d = ((D(*)(P, D, B, P))fn)(a[0].p, a[1].d, a[2].b, a[3].p);
        return true;
    case 987:
        r->d = ((D(*)(P, D, P, I))fn)(a[0].p, a[1].d, a[2].p, a[3].i);
        return true;
    case 988:
        r->d = ((D(*)(P, D, P, D))fn)(a[0].p, a[1].d, a[2].p, a[3].d);
        return true;
    case 989:
        r->d = ((D(*)(P, D, P, B))fn)(a[0].p, a[1].d, a[2].p, a[3].b);
        return true;
    case 990:
        r->d = ((D(*)(P, D, P, P))fn)(a[0].p, a[1].d, a[2].p, a[3].p);
        return true;
    case 991:
        r->d = ((D(*)(P, B, I, I))fn)(a[0].p, a[1].b, a[2].i, a[3].i);
        return true;
    case 992:
        r->d = ((D(*)(P, B, I, D))fn)(a[0].p, a[1].b, a[2].i, a[3].d);
        return true;
    case 993:
        r->d = ((D(*)(P, B, I, B))fn)(a[0].p, a[1].b, a[2].i, a[3].b);
        return true;
    case 994:
        r->d = ((D(*)(P, B, I, P))fn)(a[0].p, a[1].b, a[2].i, a[3].p);
        return true;
    case 995:
        r->d = ((D(*)(P, B, D, I))fn)(a[0].p, a[1].b, a[2].d, a[3].i);
        return true;
    case 996:
        r->d = ((D(*)(P, B, D, D))fn)(a[0].p, a[1].b, a[2].d, a[3].d);
        return true;
    case 997:
        r->d = ((D(*)(P, B, D, B))fn)(a[0].p, a[1].b, a[2].d, a[3].b);
        return true;
    case 998:
        r->d = ((D(*)(P, B, D, P))fn)(a[0].p, a[1].b, a[2].d, a[3].p);
        return true;
    case 999:
        r->d = ((D(*)(P, B, B, I))fn)(a[0].p, a[1].b, a[2].b, a[3].i);
        return true;
    case 1000:
        r->d = ((D(*)(P, B, B, D))fn)(a[0].p, a[1].b, a[2].b, a[3].d);
        return true;
    case 1001:
        r->d = ((D(*)(P, B, B, B))fn)(a[0].p, a[1].b, a[2].b, a[3].b);
        return true;
    case 1002:
        r->d = ((D(*)(P, B, B, P))fn)(a[0].p, a[1].b, a[2].b, a[3].p);
        return true;
    case 1003:
        r->d = ((D(*)(P, B, P, I))fn)(a[0].p, a[1].b, a[2].p, a[3].i);
        return true;
    case 1004:
        r->d = ((D(*)(P, B, P, D))fn)(a[0].p, a[1].b, a[2].p, a[3].d);
        return true;
    case 1005:
        r->d = ((D(*)(P, B, P, B))fn)(a[0].p, a[1].b, a[2].p, a[3].b);
        return true;
    case 1006:
        r->d = ((D(*)(P, B, P, P))fn)(a[0].p, a[1].b, a[2].p, a[3].p);
        return true;
    case 1007:
        r->d = ((D(*)(P, P, I, I))fn)(a[0].p, a[1].p, a[2].i, a[3].i);
        return true;
    case 1008:
        r->d = ((D(*)(P, P, I, D))fn)(a[0].p, a[1].p, a[2].i, a[3].d);
        return true;
    case 1009:
        r->d = ((D(*)(P, P, I, B))fn)(a[0].p, a[1].p, a[2].i, a[3].b);
        return true;
    case 1010:
        r->d = ((D(*)(P, P, I, P))fn)(a[0].p, a[1].p, a[2].i, a[3].p);
        return true;
    case 1011:
        r->d = ((D(*)(P, P, D, I))fn)(a[0].p, a[1].p, a[2].d, a[3].i);
        return true;
    case 1012:
        r->d = ((D(*)(P, P, D, D))fn)(a[0].p, a[1].p, a[2].d, a[3].d);
        return true;
    case 1013:
        r->d = ((D(*)(P, P, D, B))fn)(a[0].p, a[1].p, a[2].d, a[3].b);
        return true;
    case 1014:
        r->d = ((D(*)(P, P, D, P))fn)(a[0].p, a[1].p, a[2].d, a[3].p);
        return true;
    case 1015:
        r->d = ((D(*)(P, P, B, I))fn)(a[0].p, a[1].p, a[2].b, a[3].i);
        return true;
    case 1016:
        r->d = ((D(*)(P, P, B, D))fn)(a[0].p, a[1].p, a[2].b, a[3].d);
        return true;
    case 1017:
        r->d = ((D(*)(P, P, B, B))fn)(a[0].p, a[1].p, a[2].b, a[3].b);
        return true;
    case 1018:
        r->d = ((D(*)(P, P, B, P))fn)(a[0].p, a[1].p, a[2].b, a[3].p);
        return true;
    case 1019:
        r->d = ((D(*)(P, P, P, I))fn)(a[0].p, a[1].p, a[2].p, a[3].i);
        return true;
    case 1020:
        r->d = ((D(*)(P, P, P, D))fn)(a[0].p, a[1].p, a[2].p, a[3].d);
        return true;
    case 1021:
        r->d = ((D(*)(P, P, P, B))fn)(a[0].p, a[1].p, a[2].p, a[3].b);
        return true;
    case 1022:
        r->d = ((D(*)(P, P, P, P))fn)(a[0].p, a[1].p, a[2].p, a[3].p);
        return true;
    case 1023:
        r->b = ((B(*)(void))fn)();
        return true;
    case 1024:
        r->b = ((B(*)(I))fn)(a[0].i);
        return true;
    case 1025:
        r->b = ((B(*)(D))fn)(a[0].d);
        return true;
    case 1026:
        r->b = ((B(*)(B))fn)(a[0].b);
        return true;
    case 1027:
        r->b = ((B(*)(P))fn)(a[0].p);
        return true;
    case 1028:
        r->b = ((B(*)(I, I))fn)(a[0].i, a[1].i);
        return true;
    case 1029:
        r->b = ((B(*)(I, D))fn)(a[0].i, a[1].d);
        return true;
    case 1030:
        r->b = ((B(*)(I, B))fn)(a[0].i, a[1].b);
        return true;
    case 1031:
        r->b = ((B(*)(I, P))fn)(a[0].i, a[1].p);
        return true;
    case 1032:
        r->b = ((B(*)(D, I))fn)(a[0].d, a[1].i);
        return true;
    case 1033:
        r->b = ((B(*)(D, D))fn)(a[0].d, a[1].d);
        return true;
    case 1034:
        r->b = ((B(*)(D, B))fn)(a[0].d, a[1].b);
        return true;
    case 1035:
        r->b = ((B(*)(D, P))fn)(a[0].d, a[1].p);
        return true;
    case 1036:
        r->b = ((B(*)(B, I))fn)(a[0].b, a[1].i);
        return true;
    case 1037:
        r->b = ((B(*)(B, D))fn)(a[0].b, a[1].d);
        return true;
    case 1038:
        r->b = ((B(*)(B, B))fn)(a[0].b, a[1].b);
        return true;
    case 1039:
        r->b = ((B(*)(B, P))fn)(a[0].b, a[1].p);
        return true;
    case 1040:
        r->b = ((B(*)(P, I))fn)(a[0].p, a[1].i);
        return true;
    case 1041:
        r->b = ((B(*)(P, D))fn)(a[0].p, a[1].d);
        return true;
    case 1042:
        r->b = ((B(*)(P, B))fn)(a[0].p, a[1].b);
        return true;
    case 1043:
        r->b = ((B(*)(P, P))fn)(a[0].p, a[1].p);
        return true;
    case 1044:
        r->b = ((B(*)(I, I, I))fn)(a[0].i, a[1].i, a[2].i);
        return true;
    case 1045:
        r->b = ((B(*)(I, I, D))fn)(a[0].i, a[1].i, a[2].d);
        return true;
    case 1046:
        r->b = ((B(*)(I, I, B))fn)(a[0].i, a[1].i, a[2].b);
        return true;
    case 1047:
        r->b = ((B(*)(I, I, P))fn)(a[0].i, a[1].i, a[2].p);
        return true;
    case 1048:
        r->b = ((B(*)(I, D, I))fn)(a[0].i, a[1].d, a[2].i);
        return true;
    case 1049:
        r->b = ((B(*)(I, D, D))fn)(a[0].i, a[1].d, a[2].d);
        return true;
    case 1050:
        r->b = ((B(*)(I, D, B))fn)(a[0].i, a[1].d, a[2].b);
        return true;
    case 1051:
        r->b = ((B(*)(I, D, P))fn)(a[0].i, a[1].d, a[2].p);
        return true;
    case 1052:
        r->b = ((B(*)(I, B, I))fn)(a[0].i, a[1].b, a[2].i);
        return true;
    case 1053:
        r->b = ((B(*)(I, B, D))fn)(a[0].i, a[1].b, a[2].d);
        return true;
    case 1054:
        r->b = ((B(*)(I, B, B))fn)(a[0].i, a[1].b, a[2].b);
        return true;
    case 1055:
        r->b = ((B(*)(I, B, P))fn)(a[0].i, a[1].b, a[2].p);
        return true;
    case 1056:
        r->b = ((B(*)(I, P, I))fn)(a[0].i, a[1].p, a[2].i);
        return true;
    case 1057:
        r->b = ((B(*)(I, P, D))fn)(a[0].i, a[1].p, a[2].d);
        return true;
    case 1058:
        r->b = ((B(*)(I, P, B))fn)(a[0].i, a[1].p, a[2].b);
        return true;
    case 1059:
        r->b = ((B(*)(I, P, P))fn)(a[0].i, a[1].p, a[2].p);
        return true;
    case 1060:
        r->b = ((B(*)(D, I, I))fn)(a[0].d, a[1].i, a[2].i);
        return true;
    case 1061:
        r->b = ((B(*)(D, I, D))fn)(a[0].d, a[1].i, a[2].d);
        return true;
    case 1062:
        r->b = ((B(*)(D, I, B))fn)(a[0].d, a[1].i, a[2].b);
        return true;
    case 1063:
        r->b = ((B(*)(D, I, P))fn)(a[0].d, a[1].i, a[2].p);
        return true;
    case 1064:
        r->b = ((B(*)(D, D, I))fn)(a[0].d, a[1].d, a[2].i);
        return true;
    case 1065:
        r->b = ((B(*)(D, D, D))fn)(a[0].d, a[1].d, a[2].d);
        return true;
    case 1066:
        r->b = ((B(*)(D, D, B))fn)(a[0].d, a[1].d, a[2].b);
        return true;
    case 1067:
        r->b = ((B(*)(D, D, P))fn)(a[0].d, a[1].d, a[2].p);
        return true;
    case 1068:
        r->b = ((B(*)(D, B, I))fn)(a[0].d, a[1].b, a[2].i);
        return true;
    case 1069:
        r->b = ((B(*)(D, B, D))fn)(a[0].d, a[1].b, a[2].d);
        return true;
    case 1070:
        r->b = ((B(*)(D, B, B))fn)(a[0].d, a[1].b, a[2].b);
        return true;
    case 1071:
        r->b = ((B(*)(D, B, P))fn)(a[0].d, a[1].b, a[2].p);
        return true;
    case 1072:
        r->b = ((B(*)(D, P, I))fn)(a[0].d, a[1].p, a[2].i);
        return true;
    case 1073:
        r->b = ((B(*)(D, P, D))fn)(a[0].d, a[1].p, a[2].d);
        return true;
    case 1074:
        r->b = ((B(*)(D, P, B))fn)(a[0].d, a[1].p, a[2].b);
        return true;
    case 1075:
        r->b = ((B(*)(D, P, P))fn)(a[0].d, a[1].p, a[2].p);
        return true;
    case 1076:
        r->b = ((B(*)(B, I, I))fn)(a[0].b, a[1].i, a[2].i);
        return true;
    case 1077:
        r->b = ((B(*)(B, I, D))fn)(a[0].b, a[1].i, a[2].d);
        return true;
    case 1078:
        r->b = ((B(*)(B, I, B))fn)(a[0].b, a[1].i, a[2].b);
        return true;
    case 1079:
        r->b = ((B(*)(B, I, P))fn)(a[0].b, a[1].i, a[2].p);
        return true;
    case 1080:
        r->b = ((B(*)(B, D, I))fn)(a[0].b, a[1].d, a[2].i);
        return true;
    case 1081:
        r->b = ((B(*)(B, D, D))fn)(a[0].b, a[1].d, a[2].d);
        return true;
    case 1082:
        r->b = ((B(*)(B, D, B))fn)(a[0].b, a[1].d, a[2].b);
        return true;
    case 1083:
        r->b = ((B(*)(B, D, P))fn)(a[0].b, a[1].d, a[2].p);
        return true;
    case 1084:
        r->b = ((B(*)(B, B, I))fn)(a[0].b, a[1].b, a[2].i);
        return true;
    case 1085:
        r->b = ((B(*)(B, B, D))fn)(a[0].b, a[1].b, a[2].d);
        return true;
    case 1086:
        r->b = ((B(*)(B, B, B))fn)(a[0].b, a[1].b, a[2].b);
        return true;
    case 1087:
        r->b = ((B(*)(B, B, P))fn)(a[0].b, a[1].b, a[2].p);
        return true;
    case 1088:
        r->b = ((B(*)(B, P, I))fn)(a[0].b, a[1].p, a[2].i);
        return true;
    case 1089:
        r->b = ((B(*)(B, P, D))fn)(a[0].b, a[1].p, a[2].d);
        return true;
    case 1090:
        r->b = ((B(*)(B, P, B))fn)(a[0].b, a[1].p, a[2].b);
        return true;
    case 1091:
        r->b = ((B(*)(B, P, P))fn)(a[0].b, a[1].p, a[2].p);
        return true;
    case 1092:
        r->b = ((B(*)(P, I, I))fn)(a[0].p, a[1].i, a[2].i);
        return true;
    case 1093:
        r->b = ((B(*)(P, I, D))fn)(a[0].p, a[1].i, a[2].d);
        return true;
    case 1094:
        r->b = ((B(*)(P, I, B))fn)(a[0].p, a[1].i, a[2].b);
        return true;
    case 1095:
        r->b = ((B(*)(P, I, P))fn)(a[0].p, a[1].i, a[2].p);
        return true;
    case 1096:
        r->b = ((B(*)(P, D, I))fn)(a[0].p, a[1].d, a[2].i);
        return true;
    case 1097:
        r->b = ((B(*)(P, D, D))fn)(a[0].p, a[1].d, a[2].d);
        return true;
    case 1098:
        r->b = ((B(*)(P, D, B))fn)(a[0].p, a[1].d, a[2].b);
        return true;
    case 1099:
        r->b = ((B(*)(P, D, P))fn)(a[0].p, a[1].d, a[2].p);
        return true;
    case 1100:
        r->b = ((B(*)(P, B, I))fn)(a[0].p, a[1].b, a[2].i);
        return true;
    case 1101:
        r->b = ((B(*)(P, B, D))fn)(a[0].p, a[1].b, a[2].d);
        return true;
    case 1102:
        r->b = ((B(*)(P, B, B))fn)(a[0].p, a[1].b, a[2].b);
        return true;
    case 1103:
        r->b = ((B(*)(P, B, P))fn)(a[0].p, a[1].b, a[2].p);
        return true;
    case 1104:
        r->b = ((B(*)(P, P, I))fn)(a[0].p, a[1].p, a[2].i);
        return true;
    case 1105:
        r->b = ((B(*)(P, P, D))fn)(a[0].p, a[1].p, a[2].d);
        return true;
    case 1106:
        r->b = ((B(*)(P, P, B))fn)(a[0].p, a[1].p, a[2].b);
        return true;
    case 1107:
        r->b = ((B(*)(P, P, P))fn)(a[0].p, a[1].p, a[2].p);
        return true;
    case 1108:
        r->b = ((B(*)(I, I, I, I))fn)(a[0].i, a[1].i, a[2].i, a[3].i);
        return true;
    case 1109:
        r->b = ((B(*)(I, I, I, D))fn)(a[0].i, a[1].i, a[2].i, a[3].d);
        return true;
    case 1110:
        r->b = ((B(*)(I, I, I, B))fn)(a[0].i, a[1].i, a[2].i, a[3].b);
        return true;
    case 1111:
        r->b = ((B(*)(I, I, I, P))fn)(a[0].i, a[1].i, a[2].i, a[3].p);
        return true;
    case 1112:
        r->b = ((B(*)(I, I, D, I))fn)(a[0].i, a[1].i, a[2].d, a[3].i);
        return true;
    case 1113:
        r->b = ((B(*)(I, I, D, D))fn)(a[0].i, a[1].i, a[2].d, a[3].d);
        return true;
    case 1114:
        r->b = ((B(*)(I, I, D, B))fn)(a[0].i, a[1].i, a[2].d, a[3].b);
        return true;
    case 1115:
        r->b = ((B(*)(I, I, D, P))fn)(a[0].i, a[1].i, a[2].d, a[3].p);
        return true;
    case 1116:
        r->b = ((B(*)(I, I, B, I))fn)(a[0].i, a[1].i, a[2].b, a[3].i);
        return true;
    case 1117:
        r->b = ((B(*)(I, I, B, D))fn)(a[0].i, a[1].i, a[2].b, a[3].d);
        return true;
    case 1118:
        r->b = ((B(*)(I, I, B, B))fn)(a[0].i, a[1].i, a[2].b, a[3].b);
        return true;
    case 1119:
        r->b = ((B(*)(I, I, B, P))fn)(a[0].i, a[1].i, a[2].b, a[3].p);
        return true;
    case 1120:
        r->b = ((B(*)(I, I, P, I))fn)(a[0].i, a[1].i, a[2].p, a[3].i);
        return true;
    case 1121:
        r->b = ((B(*)(I, I, P, D))fn)(a[0].i, a[1].i, a[2].p, a[3].d);
        return true;
    case 1122:
        r->b = ((B(*)(I, I, P, B))fn)(a[0].i, a[1].i, a[2].p, a[3].b);
        return true;
    case 1123:
        r->b = ((B(*)(I, I, P, P))fn)(a[0].i, a[1].i, a[2].p, a[3].p);
        return true;
    case 1124:
        r->b = ((B(*)(I, D, I, I))fn)(a[0].i, a[1].d, a[2].i, a[3].i);
        return true;
    case 1125:
        r->b = ((B(*)(I, D, I, D))fn)(a[0].i, a[1].d, a[2].i, a[3].d);
        return true;
    case 1126:
        r->b = ((B(*)(I, D, I, B))fn)(a[0].i, a[1].d, a[2].i, a[3].b);
        return true;
    case 1127:
        r->b = ((B(*)(I, D, I, P))fn)(a[0].i, a[1].d, a[2].i, a[3].p);
        return true;
    case 1128:
        r->b = ((B(*)(I, D, D, I))fn)(a[0].i, a[1].d, a[2].d, a[3].i);
        return true;
    case 1129:
        r->b = ((B(*)(I, D, D, D))fn)(a[0].i, a[1].d, a[2].d, a[3].d);
        return true;
    case 1130:
        r->b = ((B(*)(I, D, D, B))fn)(a[0].i, a[1].d, a[2].d, a[3].b);
        return true;
    case 1131:
        r->b = ((B(*)(I, D, D, P))fn)(a[0].i, a[1].d, a[2].d, a[3].p);
        return true;
    case 1132:
        r->b = ((B(*)(I, D, B, I))fn)(a[0].i, a[1].d, a[2].b, a[3].i);
        return true;
    case 1133:
        r->b = ((B(*)(I, D, B, D))fn)(a[0].i, a[1].d, a[2].b, a[3].d);
        return true;
    case 1134:
        r->b = ((B(*)(I, D, B, B))fn)(a[0].i, a[1].d, a[2].b, a[3].b);
        return true;
    case 1135:
        r->b = ((B(*)(I, D, B, P))fn)(a[0].i, a[1].d, a[2].b, a[3].p);
        return true;
    case 1136:
        r->b = ((B(*)(I, D, P, I))fn)(a[0].i, a[1].d, a[2].p, a[3].i);
        return true;
    case 1137:
        r->b = ((B(*)(I, D, P, D))fn)(a[0].i, a[1].d, a[2].p, a[3].d);
        return true;
    case 1138:
        r->b = ((B(*)(I, D, P, B))fn)(a[0].i, a[1].d, a[2].p, a[3].b);
        return true;
    case 1139:
        r->b = ((B(*)(I, D, P, P))fn)(a[0].i, a[1].d, a[2].p, a[3].p);
        return true;
    case 1140:
        r->b = ((B(*)(I, B, I, I))fn)(a[0].i, a[1].b, a[2].i, a[3].i);
        return true;
    case 1141:
        r->b = ((B(*)(I, B, I, D))fn)(a[0].i, a[1].b, a[2].i, a[3].d);
        return true;
    case 1142:
        r->b = ((B(*)(I, B, I, B))fn)(a[0].i, a[1].b, a[2].i, a[3].b);
        return true;
    case 1143:
        r->b = ((B(*)(I, B, I, P))fn)(a[0].i, a[1].b, a[2].i, a[3].p);
        return true;
    case 1144:
        r->b = ((B(*)(I, B, D, I))fn)(a[0].i, a[1].b, a[2].d, a[3].i);
        return true;
    case 1145:
        r->b = ((B(*)(I, B, D, D))fn)(a[0].i, a[1].b, a[2].d, a[3].d);
        return true;
    case 1146:
        r->b = ((B(*)(I, B, D, B))fn)(a[0].i, a[1].b, a[2].d, a[3].b);
        return true;
    case 1147:
        r->b = ((B(*)(I, B, D, P))fn)(a[0].i, a[1].b, a[2].d, a[3].p);
        return true;
    case 1148:
        r->b = ((B(*)(I, B, B, I))fn)(a[0].i, a[1].b, a[2].b, a[3].i);
        return true;
    case 1149:
        r->b = ((B(*)(I, B, B, D))fn)(a[0].i, a[1].b, a[2].b, a[3].d);
        return true;
    case 1150:
        r->b = ((B(*)(I, B, B, B))fn)(a[0].i, a[1].b, a[2].b, a[3].b);
        return true;
    case 1151:
        r->b = ((B(*)(I, B, B, P))fn)(a[0].i, a[1].b, a[2].b, a[3].p);
        return true;
    case 1152:
        r->b = ((B(*)(I, B, P, I))fn)(a[0].i, a[1].b, a[2].p, a[3].i);
        return true;
    case 1153:
        r->b = ((B(*)(I, B, P, D))fn)(a[0].i, a[1].b, a[2].p, a[3].d);
        return true;
    case 1154:
        r->b = ((B(*)(I, B, P, B))fn)(a[0].i, a[1].b, a[2].p, a[3].b);
        return true;
    case 1155:
        r->b = ((B(*)(I, B, P, P))fn)(a[0].i, a[1].b, a[2].p, a[3].p);
        return true;
    case 1156:
        r->b = ((B(*)(I, P, I, I))fn)(a[0].i, a[1].p, a[2].i, a[3].i);
        return true;
    case 1157:
        r->b = ((B(*)(I, P, I, D))fn)(a[0].i, a[1].p, a[2].i, a[3].d);
        return true;
    case 1158:
        r->b = ((B(*)(I, P, I, B))fn)(a[0].i, a[1].p, a[2].i, a[3].b);
        return true;
    case 1159:
        r->b = ((B(*)(I, P, I, P))fn)(a[0].i, a[1].p, a[2].i, a[3].p);
        return true;
    case 1160:
        r->b = ((B(*)(I, P, D, I))fn)(a[0].i, a[1].p, a[2].d, a[3].i);
        return true;
    case 1161:
        r->b = ((B(*)(I, P, D, D))fn)(a[0].i, a[1].p, a[2].d, a[3].d);
        return true;
    case 1162:
        r->b = ((B(*)(I, P, D, B))fn)(a[0].i, a[1].p, a[2].d, a[3].b);
        return true;
    case 1163:
        r->b = ((B(*)(I, P, D, P))fn)(a[0].i, a[1].p, a[2].d, a[3].p);
        return true;
    case 1164:
        r->b = ((B(*)(I, P, B, I))fn)(a[0].i, a[1].p, a[2].b, a[3].i);
        return true;
    case 1165:
        r->b = ((B(*)(I, P, B, D))fn)(a[0].i, a[1].p, a[2].b, a[3].d);
        return true;
    case 1166:
        r->b = ((B(*)(I, P, B, B))fn)(a[0].i, a[1].p, a[2].b, a[3].b);
        return true;
    case 1167:
        r->b = ((B(*)(I, P, B, P))fn)(a[0].i, a[1].p, a[2].b, a[3].p);
        return true;
    case 1168:
        r->b = ((B(*)(I, P, P, I))fn)(a[0].i, a[1].p, a[2].p, a[3].i);
        return true;
    case 1169:
        r->b = ((B(*)(I, P, P, D))fn)(a[0].i, a[1].p, a[2].p, a[3].d);
        return true;
    case 1170:
        r->b = ((B(*)(I, P, P, B))fn)(a[0].i, a[1].p, a[2].p, a[3].b);
        return true;
    case 1171:
        r->b = ((B(*)(I, P, P, P))fn)(a[0].i, a[1].p, a[2].p, a[3].p);
        return true;
    case 1172:
        r->b = ((B(*)(D, I, I, I))fn)(a[0].d, a[1].i, a[2].i, a[3].i);
        return true;
    case 1173:
        r->b = ((B(*)(D, I, I, D))fn)(a[0].d, a[1].i, a[2].i, a[3].d);
        return true;
    case 1174:
        r->b = ((B(*)(D, I, I, B))fn)(a[0].d, a[1].i, a[2].i, a[3].b);
        return true;
    case 1175:
        r->b = ((B(*)(D, I, I, P))fn)(a[0].d, a[1].i, a[2].i, a[3].p);
        return true;
    case 1176:
        r->b = ((B(*)(D, I, D, I))fn)(a[0].d, a[1].i, a[2].d, a[3].i);
        return true;
    case 1177:
        r->b = ((B(*)(D, I, D, D))fn)(a[0].d, a[1].i, a[2].d, a[3].d);
        return true;
    case 1178:
        r->b = ((B(*)(D, I, D, B))fn)(a[0].d, a[1].i, a[2].d, a[3].b);
        return true;
    case 1179:
        r->b = ((B(*)(D, I, D, P))fn)(a[0].d, a[1].i, a[2].d, a[3].p);
        return true;
    case 1180:
        r->b = ((B(*)(D, I, B, I))fn)(a[0].d, a[1].i, a[2].b, a[3].i);
        return true;
    case 1181:
        r->b = ((B(*)(D, I, B, D))fn)(a[0].d, a[1].i, a[2].b, a[3].d);
        return true;
    case 1182:
        r->b = ((B(*)(D, I, B, B))fn)(a[0].d, a[1].i, a[2].b, a[3].b);
        return true;
    case 1183:
        r->b = ((B(*)(D, I, B, P))fn)(a[0].d, a[1].i, a[2].b, a[3].p);
        return true;
    case 1184:
        r->b = ((B(*)(D, I, P, I))fn)(a[0].d, a[1].i, a[2].p, a[3].i);
        return true;
    case 1185:
        r->b = ((B(*)(D, I, P, D))fn)(a[0].d, a[1].i, a[2].p, a[3].d);
        return true;
    case 1186:
        r->b = ((B(*)(D, I, P, B))fn)(a[0].d, a[1].i, a[2].p, a[3].b);
        return true;
    case 1187:
        r->b = ((B(*)(D, I, P, P))fn)(a[0].d, a[1].i, a[2].p, a[3].p);
        return true;
    case 1188:
        r->b = ((B(*)(D, D, I, I))fn)(a[0].d, a[1].d, a[2].i, a[3].i);
        return true;
    case 1189:
        r->b = ((B(*)(D, D, I, D))fn)(a[0].d, a[1].d, a[2].i, a[3].d);
        return true;
    case 1190:
        r->b = ((B(*)(D, D, I, B))fn)(a[0].d, a[1].d, a[2].i, a[3].b);
        return true;
    case 1191:
        r->b = ((B(*)(D, D, I, P))fn)(a[0].d, a[1].d, a[2].i, a[3].p);
        return true;
    case 1192:
        r->b = ((B(*)(D, D, D, I))fn)(a[0].d, a[1].d, a[2].d, a[3].i);
        return true;
    case 1193:
        r->b = ((B(*)(D, D, D, D))fn)(a[0].d, a[1].d, a[2].d, a[3].d);
        return true;
    case 1194:
        r->b = ((B(*)(D, D, D, B))fn)(a[0].d, a[1].d, a[2].d, a[3].b);
        return true;
    case 1195:
        r->b = ((B(*)(D, D, D, P))fn)(a[0].d, a[1].d, a[2].d, a[3].p);
        return true;
    case 1196:
        r->b = ((B(*)(D, D, B, I))fn)(a[0].d, a[1].d, a[2].b, a[3].i);
        return true;
    case 1197:
        r->b = ((B(*)(D, D, B, D))fn)(a[0].d, a[1].d, a[2].b, a[3].d);
        return true;
    case 1198:
        r->b = ((B(*)(D, D, B, B))fn)(a[0].d, a[1].d, a[2].b, a[3].b);
        return true;
    case 1199:
        r->b = ((B(*)(D, D, B, P))fn)(a[0].d, a[1].d, a[2].b, a[3].p);
        return true;
    case 1200:
        r->b = ((B(*)(D, D, P, I))fn)(a[0].d, a[1].d, a[2].p, a[3].i);
        return true;
    case 1201:
        r->b = ((B(*)(D, D, P, D))fn)(a[0].d, a[1].d, a[2].p, a[3].d);
        return true;
    case 1202:
        r->b = ((B(*)(D, D, P, B))fn)(a[0].d, a[1].d, a[2].p, a[3].b);
        return true;
    case 1203:
        r->b = ((B(*)(D, D, P, P))fn)(a[0].d, a[1].d, a[2].p, a[3].p);
        return true;
    case 1204:
        r->b = ((B(*)(D, B, I, I))fn)(a[0].d, a[1].b, a[2].i, a[3].i);
        return true;
    case 1205:
        r->b = ((B(*)(D, B, I, D))fn)(a[0].d, a[1].b, a[2].i, a[3].d);
        return true;
    case 1206:
        r->b = ((B(*)(D, B, I, B))fn)(a[0].d, a[1].b, a[2].i, a[3].b);
        return true;
    case 1207:
        r->b = ((B(*)(D, B, I, P))fn)(a[0].d, a[1].b, a[2].i, a[3].p);
        return true;
    case 1208:
        r->b = ((B(*)(D, B, D, I))fn)(a[0].d, a[1].b, a[2].d, a[3].i);
        return true;
    case 1209:
        r->b = ((B(*)(D, B, D, D))fn)(a[0].d, a[1].b, a[2].d, a[3].d);
        return true;
    case 1210:
        r->b = ((B(*)(D, B, D, B))fn)(a[0].d, a[1].b, a[2].d, a[3].b);
        return true;
    case 1211:
        r->b = ((B(*)(D, B, D, P))fn)(a[0].d, a[1].b, a[2].d, a[3].p);
        return true;
    case 1212:
        r->b = ((B(*)(D, B, B, I))fn)(a[0].d, a[1].b, a[2].b, a[3].i);
        return true;
    case 1213:
        r->b = ((B(*)(D, B, B, D))fn)(a[0].d, a[1].b, a[2].b, a[3].d);
        return true;
    case 1214:
        r->b = ((B(*)(D, B, B, B))fn)(a[0].d, a[1].b, a[2].b, a[3].b);
        return true;
    case 1215:
        r->b = ((B(*)(D, B, B, P))fn)(a[0].d, a[1].b, a[2].b, a[3].p);
        return true;
    case 1216:
        r->b = ((B(*)(D, B, P, I))fn)(a[0].d, a[1].b, a[2].p, a[3].i);
        return true;
    case 1217:
        r->b = ((B(*)(D, B, P, D))fn)(a[0].d, a[1].b, a[2].p, a[3].d);
        return true;
    case 1218:
        r->b = ((B(*)(D, B, P, B))fn)(a[0].d, a[1].b, a[2].p, a[3].b);
        return true;
    case 1219:
        r->b = ((B(*)(D, B, P, P))fn)(a[0].d, a[1].b, a[2].p, a[3].p);
        return true;
    case 1220:
        r->b = ((B(*)(D, P, I, I))fn)(a[0].d, a[1].p, a[2].i, a[3].i);
        return true;
    case 1221:
        r->b = ((B(*)(D, P, I, D))fn)(a[0].d, a[1].p, a[2].i, a[3].d);
        return true;
    case 1222:
        r->b = ((B(*)(D, P, I, B))fn)(a[0].d, a[1].p, a[2].i, a[3].b);
        return true;
    case 1223:
        r->b = ((B(*)(D, P, I, P))fn)(a[0].d, a[1].p, a[2].i, a[3].p);
        return true;
    case 1224:
        r->b = ((B(*)(D, P, D, I))fn)(a[0].d, a[1].p, a[2].d, a[3].i);
        return true;
    case 1225:
        r->b = ((B(*)(D, P, D, D))fn)(a[0].d, a[1].p, a[2].d, a[3].d);
        return true;
    case 1226:
        r->b = ((B(*)(D, P, D, B))fn)(a[0].d, a[1].p, a[2].d, a[3].b);
        return true;
    case 1227:
        r->b = ((B(*)(D, P, D, P))fn)(a[0].d, a[1].p, a[2].d, a[3].p);
        return true;
    case 1228:
        r->b = ((B(*)(D, P, B, I))fn)(a[0].d, a[1].p, a[2].b, a[3].i);
        return true;
    case 1229:
        r->b = ((B(*)(D, P, B, D))fn)(a[0].d, a[1].p, a[2].b, a[3].d);
        return true;
    case 1230:
        r->b = ((B(*)(D, P, B, B))fn)(a[0].d, a[1].p, a[2].b, a[3].b);
        return true;
    case 1231:
        r->b = ((B(*)(D, P, B, P))fn)(a[0].d, a[1].p, a[2].b, a[3].p);
        return true;
    case 1232:
        r->b = ((B(*)(D, P, P, I))fn)(a[0].d, a[1].p, a[2].p, a[3].i);
        return true;
    case 1233:
        r->b = ((B(*)(D, P, P, D))fn)(a[0].d, a[1].p, a[2].p, a[3].d);
        return true;
    case 1234:
        r->b = ((B(*)(D, P, P, B))fn)(a[0].d, a[1].p, a[2].p, a[3].b);
        return true;
    case 1235:
        r->b = ((B(*)(D, P, P, P))fn)(a[0].d, a[1].p, a[2].p, a[3].p);
        return true;
    case 1236:
        r->b = ((B(*)(B, I, I, I))fn)(a[0].b, a[1].i, a[2].i, a[3].i);
        return true;
    case 1237:
        r->b = ((B(*)(B, I, I, D))fn)(a[0].b, a[1].i, a[2].i, a[3].d);
        return true;
    case 1238:
        r->b = ((B(*)(B, I, I, B))fn)(a[0].b, a[1].i, a[2].i, a[3].b);
        return true;
    case 1239:
        r->b = ((B(*)(B, I, I, P))fn)(a[0].b, a[1].i, a[2].i, a[3].p);
        return true;
    case 1240:
        r->b = ((B(*)(B, I, D, I))fn)(a[0].b, a[1].i, a[2].d, a[3].i);
        return true;
    case 1241:
        r->b = ((B(*)(B, I, D, D))fn)(a[0].b, a[1].i, a[2].d, a[3].d);
        return true;
    case 1242:
        r->b = ((B(*)(B, I, D, B))fn)(a[0].b, a[1].i, a[2].d, a[3].b);
        return true;
    case 1243:
        r->b = ((B(*)(B, I, D, P))fn)(a[0].b, a[1].i, a[2].d, a[3].p);
        return true;
    case 1244:
        r->b = ((B(*)(B, I, B, I))fn)(a[0].b, a[1].i, a[2].b, a[3].i);
        return true;
    case 1245:
        r->b = ((B(*)(B, I, B, D))fn)(a[0].b, a[1].i, a[2].b, a[3].d);
        return true;
    case 1246:
        r->b = ((B(*)(B, I, B, B))fn)(a[0].b, a[1].i, a[2].b, a[3].b);
        return true;
    case 1247:
        r->b = ((B(*)(B, I, B, P))fn)(a[0].b, a[1].i, a[2].b, a[3].p);
        return true;
    case 1248:
        r->b = ((B(*)(B, I, P, I))fn)(a[0].b, a[1].i, a[2].p, a[3].i);
        return true;
    case 1249:
        r->b = ((B(*)(B, I, P, D))fn)(a[0].b, a[1].i, a[2].p, a[3].d);
        return true;
    case 1250:
        r->b = ((B(*)(B, I, P, B))fn)(a[0].b, a[1].i, a[2].p, a[3].b);
        return true;
    case 1251:
        r->b = ((B(*)(B, I, P, P))fn)(a[0].b, a[1].i, a[2].p, a[3].p);
        return true;
    case 1252:
        r->b = ((B(*)(B, D, I, I))fn)(a[0].b, a[1].d, a[2].i, a[3].i);
        return true;
    case 1253:
        r->b = ((B(*)(B, D, I, D))fn)(a[0].b, a[1].d, a[2].i, a[3].d);
        return true;
    case 1254:
        r->b = ((B(*)(B, D, I, B))fn)(a[0].b, a[1].d, a[2].i, a[3].b);
        return true;
    case 1255:
        r->b = ((B(*)(B, D, I, P))fn)(a[0].b, a[1].d, a[2].i, a[3].p);
        return true;
    case 1256:
        r->b = ((B(*)(B, D, D, I))fn)(a[0].b, a[1].d, a[2].d, a[3].i);
        return true;
    case 1257:
        r->b = ((B(*)(B, D, D, D))fn)(a[0].b, a[1].d, a[2].d, a[3].d);
        return true;
    case 1258:
        r->b = ((B(*)(B, D, D, B))fn)(a[0].b, a[1].d, a[2].d, a[3].b);
        return true;
    case 1259:
        r->b = ((B(*)(B, D, D, P))fn)(a[0].b, a[1].d, a[2].d, a[3].p);
        return true;
    case 1260:
        r->b = ((B(*)(B, D, B, I))fn)(a[0].b, a[1].d, a[2].b, a[3].i);
        return true;
    case 1261:
        r->b = ((B(*)(B, D, B, D))fn)(a[0].b, a[1].d, a[2].b, a[3].d);
        return true;
    case 1262:
        r->b = ((B(*)(B, D, B, B))fn)(a[0].b, a[1].d, a[2].b, a[3].b);
        return true;
    case 1263:
        r->b = ((B(*)(B, D, B, P))fn)(a[0].b, a[1].d, a[2].b, a[3].p);
        return true;
    case 1264:
        r->b = ((B(*)(B, D, P, I))fn)(a[0].b, a[1].d, a[2].p, a[3].i);
        return true;
    case 1265:
        r->b = ((B(*)(B, D, P, D))fn)(a[0].b, a[1].d, a[2].p, a[3].d);
        return true;
    case 1266:
        r->b = ((B(*)(B, D, P, B))fn)(a[0].b, a[1].d, a[2].p, a[3].b);
        return true;
    case 1267:
        r->b = ((B(*)(B, D, P, P))fn)(a[0].b, a[1].d, a[2].p, a[3].p);
        return true;
    case 1268:
        r->b = ((B(*)(B, B, I, I))fn)(a[0].b, a[1].b, a[2].i, a[3].i);
        return true;
    case 1269:
        r->b = ((B(*)(B, B, I, D))fn)(a[0].b, a[1].b, a[2].i, a[3].d);
        return true;
    case 1270:
        r->b = ((B(*)(B, B, I, B))fn)(a[0].b, a[1].b, a[2].i, a[3].b);
        return true;
    case 1271:
        r->b = ((B(*)(B, B, I, P))fn)(a[0].b, a[1].b, a[2].i, a[3].p);
        return true;
    case 1272:
        r->b = ((B(*)(B, B, D, I))fn)(a[0].b, a[1].b, a[2].d, a[3].i);
        return true;
    case 1273:
        r->b = ((B(*)(B, B, D, D))fn)(a[0].b, a[1].b, a[2].d, a[3].d);
        return true;
    case 1274:
        r->b = ((B(*)(B, B, D, B))fn)(a[0].b, a[1].b, a[2].d, a[3].b);
        return true;
    case 1275:
        r->b = ((B(*)(B, B, D, P))fn)(a[0].b, a[1].b, a[2].d, a[3].p);
        return true;
    case 1276:
        r->b = ((B(*)(B, B, B, I))fn)(a[0].b, a[1].b, a[2].b, a[3].i);
        return true;
    case 1277:
        r->b = ((B(*)(B, B, B, D))fn)(a[0].b, a[1].b, a[2].b, a[3].d);
        return true;
    case 1278:
        r->b = ((B(*)(B, B, B, B))fn)(a[0].b, a[1].b, a[2].b, a[3].b);
        return true;
    case 1279:
        r->b = ((B(*)(B, B, B, P))fn)(a[0].b, a[1].b, a[2].b, a[3].p);
        return true;
    case 1280:
        r->b = ((B(*)(B, B, P, I))fn)(a[0].b, a[1].b, a[2].p, a[3].i);
        return true;
    case 1281:
        r->b = ((B(*)(B, B, P, D))fn)(a[0].b, a[1].b, a[2].p, a[3].d);
        return true;
    case 1282:
        r->b = ((B(*)(B, B, P, B))fn)(a[0].b, a[1].b, a[2].p, a[3].b);
        return true;
    case 1283:
        r->b = ((B(*)(B, B, P, P))fn)(a[0].b, a[1].b, a[2].p, a[3].p);
        return true;
    case 1284:
        r->b = ((B(*)(B, P, I, I))fn)(a[0].b, a[1].p, a[2].i, a[3].i);
        return true;
    case 1285:
        r->b = ((B(*)(B, P, I, D))fn)(a[0].b, a[1].p, a[2].i, a[3].d);
        return true;
    case 1286:
        r->b = ((B(*)(B, P, I, B))fn)(a[0].b, a[1].p, a[2].i, a[3].b);
        return true;
    case 1287:
        r->b = ((B(*)(B, P, I, P))fn)(a[0].b, a[1].p, a[2].i, a[3].p);
        return true;
    case 1288:
        r->b = ((B(*)(B, P, D, I))fn)(a[0].b, a[1].p, a[2].d, a[3].i);
        return true;
    case 1289:
        r->b = ((B(*)(B, P, D, D))fn)(a[0].b, a[1].p, a[2].d, a[3].d);
        return true;
    case 1290:
        r->b = ((B(*)(B, P, D, B))fn)(a[0].b, a[1].p, a[2].d, a[3].b);
        return true;
    case 1291:
        r->b = ((B(*)(B, P, D, P))fn)(a[0].b, a[1].p, a[2].d, a[3].p);
        return true;
    case 1292:
        r->b = ((B(*)(B, P, B, I))fn)(a[0].b, a[1].p, a[2].b, a[3].i);
        return true;
    case 1293:
        r->b = ((B(*)(B, P, B, D))fn)(a[0].b, a[1].p, a[2].b, a[3].d);
        return true;
    case 1294:
        r->b = ((B(*)(B, P, B, B))fn)(a[0].b, a[1].p, a[2].b, a[3].b);
        return true;
    case 1295:
        r->b = ((B(*)(B, P, B, P))fn)(a[0].b, a[1].p, a[2].b, a[3].p);
        return true;
    case 1296:
        r->b = ((B(*)(B, P, P, I))fn)(a[0].b, a[1].p, a[2].p, a[3].i);
        return true;
    case 1297:
        r->b = ((B(*)(B, P, P, D))fn)(a[0].b, a[1].p, a[2].p, a[3].d);
        return true;
    case 1298:
        r->b = ((B(*)(B, P, P, B))fn)(a[0].b, a[1].p, a[2].p, a[3].b);
        return true;
    case 1299:
        r->b = ((B(*)(B, P, P, P))fn)(a[0].b, a[1].p, a[2].p, a[3].p);
        return true;
    case 1300:
        r->b = ((B(*)(P, I, I, I))fn)(a[0].p, a[1].i, a[2].i, a[3].i);
        return true;
    case 1301:
        r->b = ((B(*)(P, I, I, D))fn)(a[0].p, a[1].i, a[2].i, a[3].d);
        return true;
    case 1302:
        r->b = ((B(*)(P, I, I, B))fn)(a[0].p, a[1].i, a[2].i, a[3].b);
        return true;
    case 1303:
        r->b = ((B(*)(P, I, I, P))fn)(a[0].p, a[1].i, a[2].i, a[3].p);
        return true;
    case 1304:
        r->b = ((B(*)(P, I, D, I))fn)(a[0].p, a[1].i, a[2].d, a[3].i);
        return true;
    case 1305:
        r->b = ((B(*)(P, I, D, D))fn)(a[0].p, a[1].i, a[2].d, a[3].d);
        return true;
    case 1306:
        r->b = ((B(*)(P, I, D, B))fn)(a[0].p, a[1].i, a[2].d, a[3].b);
        return true;
    case 1307:
        r->b = ((B(*)(P, I, D, P))fn)(a[0].p, a[1].i, a[2].d, a[3].p);
        return true;
    case 1308:
        r->b = ((B(*)(P, I, B, I))fn)(a[0].p, a[1].i, a[2].b, a[3].i);
        return true;
    case 1309:
        r->b = ((B(*)(P, I, B, D))fn)(a[0].p, a[1].i, a[2].b, a[3].d);
        return true;
    case 1310:
        r->b = ((B(*)(P, I, B, B))fn)(a[0].p, a[1].i, a[2].b, a[3].b);
        return true;
    case 1311:
        r->b = ((B(*)(P, I, B, P))fn)(a[0].p, a[1].i, a[2].b, a[3].p);
        return true;
    case 1312:
        r->b = ((B(*)(P, I, P, I))fn)(a[0].p, a[1].i, a[2].p, a[3].i);
        return true;
    case 1313:
        r->b = ((B(*)(P, I, P, D))fn)(a[0].p, a[1].i, a[2].p, a[3].d);
        return true;
    case 1314:
        r->b = ((B(*)(P, I, P, B))fn)(a[0].p, a[1].i, a[2].p, a[3].b);
        return true;
    case 1315:
        r->b = ((B(*)(P, I, P, P))fn)(a[0].p, a[1].i, a[2].p, a[3].p);
        return true;
    case 1316:
        r->b = ((B(*)(P, D, I, I))fn)(a[0].p, a[1].d, a[2].i, a[3].i);
        return true;
    case 1317:
        r->b = ((B(*)(P, D, I, D))fn)(a[0].p, a[1].d, a[2].i, a[3].d);
        return true;
    case 1318:
        r->b = ((B(*)(P, D, I, B))fn)(a[0].p, a[1].d, a[2].i, a[3].b);
        return true;
    case 1319:
        r->b = ((B(*)(P, D, I, P))fn)(a[0].p, a[1].d, a[2].i, a[3].p);
        return true;
    case 1320:
        r->b = ((B(*)(P, D, D, I))fn)(a[0].p, a[1].d, a[2].d, a[3].i);
        return true;
    case 1321:
        r->b = ((B(*)(P, D, D, D))fn)(a[0].p, a[1].d, a[2].d, a[3].d);
        return true;
    case 1322:
        r->b = ((B(*)(P, D, D, B))fn)(a[0].p, a[1].d, a[2].d, a[3].b);
        return true;
    case 1323:
        r->b = ((B(*)(P, D, D, P))fn)(a[0].p, a[1].d, a[2].d, a[3].p);
        return true;
    case 1324:
        r->b = ((B(*)(P, D, B, I))fn)(a[0].p, a[1].d, a[2].b, a[3].i);
        return true;
    case 1325:
        r->b = ((B(*)(P, D, B, D))fn)(a[0].p, a[1].d, a[2].b, a[3].d);
        return true;
    case 1326:
        r->b = ((B(*)(P, D, B, B))fn)(a[0].p, a[1].d, a[2].b, a[3].b);
        return true;
    case 1327:
        r->b = ((B(*)(P, D, B, P))fn)(a[0].p, a[1].d, a[2].b, a[3].p);
        return true;
    case 1328:
        r->b = ((B(*)(P, D, P, I))fn)(a[0].p, a[1].d, a[2].p, a[3].i);
        return true;
    case 1329:
        r->b = ((B(*)(P, D, P, D))fn)(a[0].p, a[1].d, a[2].p, a[3].d);
        return true;
    case 1330:
        r->b = ((B(*)(P, D, P, B))fn)(a[0].p, a[1].d, a[2].p, a[3].b);
        return true;
    case 1331:
        r->b = ((B(*)(P, D, P, P))fn)(a[0].p, a[1].d, a[2].p, a[3].p);
        return true;
    case 1332:
        r->b = ((B(*)(P, B, I, I))fn)(a[0].p, a[1].b, a[2].i, a[3].i);
        return true;
    case 1333:
        r->b = ((B(*)(P, B, I, D))fn)(a[0].p, a[1].b, a[2].i, a[3].d);
        return true;
    case 1334:
        r->b = ((B(*)(P, B, I, B))fn)(a[0].p, a[1].b, a[2].i, a[3].b);
        return true;
    case 1335:
        r->b = ((B(*)(P, B, I, P))fn)(a[0].p, a[1].b, a[2].i, a[3].p);
        return true;
    case 1336:
        r->b = ((B(*)(P, B, D, I))fn)(a[0].p, a[1].b, a[2].d, a[3].i);
        return true;
    case 1337:
        r->b = ((B(*)(P, B, D, D))fn)(a[0].p, a[1].b, a[2].d, a[3].d);
        return true;
    case 1338:
        r->b = ((B(*)(P, B, D, B))fn)(a[0].p, a[1].b, a[2].d, a[3].b);
        return true;
    case 1339:
        r->b = ((B(*)(P, B, D, P))fn)(a[0].p, a[1].b, a[2].d, a[3].p);
        return true;
    case 1340:
        r->b = ((B(*)(P, B, B, I))fn)(a[0].p, a[1].b, a[2].b, a[3].i);
        return true;
    case 1341:
        r->b = ((B(*)(P, B, B, D))fn)(a[0].p, a[1].b, a[2].b, a[3].d);
        return true;
    case 1342:
        r->b = ((B(*)(P, B, B, B))fn)(a[0].p, a[1].b, a[2].b, a[3].b);
        return true;
    case 1343:
        r->b = ((B(*)(P, B, B, P))fn)(a[0].p, a[1].b, a[2].b, a[3].p);
        return true;
    case 1344:
        r->b = ((B(*)(P, B, P, I))fn)(a[0].p, a[1].b, a[2].p, a[3].i);
        return true;
    case 1345:
        r->b = ((B(*)(P, B, P, D))fn)(a[0].p, a[1].b, a[2].p, a[3].d);
        return true;
    case 1346:
        r->b = ((B(*)(P, B, P, B))fn)(a[0].p, a[1].b, a[2].p, a[3].b);
        return true;
    case 1347:
        r->b = ((B(*)(P, B, P, P))fn)(a[0].p, a[1].b, a[2].p, a[3].p);
        return true;
    case 1348:
        r->b = ((B(*)(P, P, I, I))fn)(a[0].p, a[1].p, a[2].i, a[3].i);
        return true;
    case 1349:
        r->b = ((B(*)(P, P, I, D))fn)(a[0].p, a[1].p, a[2].i, a[3].d);
        return true;
    case 1350:
        r->b = ((B(*)(P, P, I, B))fn)(a[0].p, a[1].p, a[2].i, a[3].b);
        return true;
    case 1351:
        r->b = ((B(*)(P, P, I, P))fn)(a[0].p, a[1].p, a[2].i, a[3].p);
        return true;
    case 1352:
        r->b = ((B(*)(P, P, D, I))fn)(a[0].p, a[1].p, a[2].d, a[3].i);
        return true;
    case 1353:
        r->b = ((B(*)(P, P, D, D))fn)(a[0].p, a[1].p, a[2].d, a[3].d);
        return true;
    case 1354:
        r->b = ((B(*)(P, P, D, B))fn)(a[0].p, a[1].p, a[2].d, a[3].b);
        return true;
    case 1355:
        r->b = ((B(*)(P, P, D, P))fn)(a[0].p, a[1].p, a[2].d, a[3].p);
        return true;
    case 1356:
        r->b = ((B(*)(P, P, B, I))fn)(a[0].p, a[1].p, a[2].b, a[3].i);
        return true;
    case 1357:
        r->b = ((B(*)(P, P, B, D))fn)(a[0].p, a[1].p, a[2].b, a[3].d);
        return true;
    case 1358:
        r->b = ((B(*)(P, P, B, B))fn)(a[0].p, a[1].p, a[2].b, a[3].b);
        return true;
    case 1359:
        r->b = ((B(*)(P, P, B, P))fn)(a[0].p, a[1].p, a[2].b, a[3].p);
        return true;
    case 1360:
        r->b = ((B(*)(P, P, P, I))fn)(a[0].p, a[1].p, a[2].p, a[3].i);
        return true;
    case 1361:
        r->b = ((B(*)(P, P, P, D))fn)(a[0].p, a[1].p, a[2].p, a[3].d);
        return true;
    case 1362:
        r->b = ((B(*)(P, P, P, B))fn)(a[0].p, a[1].p, a[2].p, a[3].b);
        return true;
    case 1363:
        r->b = ((B(*)(P, P, P, P))fn)(a[0].p, a[1].p, a[2].p, a[3].p);
        return true;
    case 1364:
        r->p = ((P(*)(void))fn)();
        return true;
    case 1365:
        r->p = ((P(*)(I))fn)(a[0].i);
        return true;
    case 1366:
        r->p = ((P(*)(D))fn)(a[0].d);
        return true;
    case 1367:
        r->p = ((P(*)(B))fn)(a[0].b);
        return true;
    case 1368:
        r->p = ((P(*)(P))fn)(a[0].p);
        return true;
    case 1369:
        r->p = ((P(*)(I, I))fn)(a[0].i, a[1].i);
        return true;
    case 1370:
        r->p = ((P(*)(I, D))fn)(a[0].i, a[1].d);
        return true;
    case 1371:
        r->p = ((P(*)(I, B))fn)(a[0].i, a[1].b);
        return true;
    case 1372:
        r->p = ((P(*)(I, P))fn)(a[0].i, a[1].p);
        return true;
    case 1373:
        r->p = ((P(*)(D, I))fn)(a[0].d, a[1].i);
        return true;
    case 1374:
        r->p = ((P(*)(D, D))fn)(a[0].d, a[1].d);
        return true;
    case 1375:
        r->p = ((P(*)(D, B))fn)(a[0].d, a[1].b);
        return true;
    case 1376:
        r->p = ((P(*)(D, P))fn)(a[0].d, a[1].p);
        return true;
    case 1377:
        r->p = ((P(*)(B, I))fn)(a[0].b, a[1].i);
        return true;
    case 1378:
        r->p = ((P(*)(B, D))fn)(a[0].b, a[1].d);
        return true;
    case 1379:
        r->p = ((P(*)(B, B))fn)(a[0].b, a[1].b);
        return true;
    case 1380:
        r->p = ((P(*)(B, P))fn)(a[0].b, a[1].p);
        return true;
    case 1381:
        r->p = ((P(*)(P, I))fn)(a[0].p, a[1].i);
        return true;
    case 1382:
        r->p = ((P(*)(P, D))fn)(a[0].p, a[1].d);
        return true;
    case 1383:
        r->p = ((P(*)(P, B))fn)(a[0].p, a[1].b);
        return true;
    case 1384:
        r->p = ((P(*)(P, P))fn)(a[0].p, a[1].p);
        return true;
    case 1385:
        r->p = ((P(*)(I, I, I))fn)(a[0].i, a[1].i, a[2].i);
        return true;
    case 1386:
        r->p = ((P(*)(I, I, D))fn)(a[0].i, a[1].i, a[2].d);
        return true;
    case 1387:
        r->p = ((P(*)(I, I, B))fn)(a[0].i, a[1].i, a[2].b);
        return true;
    case 1388:
        r->p = ((P(*)(I, I, P))fn)(a[0].i, a[1].i, a[2].p);
        return true;
    case 1389:
        r->p = ((P(*)(I, D, I))fn)(a[0].i, a[1].d, a[2].i);
        return true;
    case 1390:
        r->p = ((P(*)(I, D, D))fn)(a[0].i, a[1].d, a[2].d);
        return true;
    case 1391:
        r->p = ((P(*)(I, D, B))fn)(a[0].i, a[1].d, a[2].b);
        return true;
    case 1392:
        r->p = ((P(*)(I, D, P))fn)(a[0].i, a[1].d, a[2].p);
        return true;
    case 1393:
        r->p = ((P(*)(I, B, I))fn)(a[0].i, a[1].b, a[2].i);
        return true;
    case 1394:
        r->p = ((P(*)(I, B, D))fn)(a[0].i, a[1].b, a[2].d);
        return true;
    case 1395:
        r->p = ((P(*)(I, B, B))fn)(a[0].i, a[1].b, a[2].b);
        return true;
    case 1396:
        r->p = ((P(*)(I, B, P))fn)(a[0].i, a[1].b, a[2].p);
        return true;
    case 1397:
        r->p = ((P(*)(I, P, I))fn)(a[0].i, a[1].p, a[2].i);
        return true;
    case 1398:
        r->p = ((P(*)(I, P, D))fn)(a[0].i, a[1].p, a[2].d);
        return true;
    case 1399:
        r->p = ((P(*)(I, P, B))fn)(a[0].i, a[1].p, a[2].b);
        return true;
    case 1400:
        r->p = ((P(*)(I, P, P))fn)(a[0].i, a[1].p, a[2].p);
        return true;
    case 1401:
        r->p = ((P(*)(D, I, I))fn)(a[0].d, a[1].i, a[2].i);
        return true;
    case 1402:
        r->p = ((P(*)(D, I, D))fn)(a[0].d, a[1].i, a[2].d);
        return true;
    case 1403:
        r->p = ((P(*)(D, I, B))fn)(a[0].d, a[1].i, a[2].b);
        return true;
    case 1404:
        r->p = ((P(*)(D, I, P))fn)(a[0].d, a[1].i, a[2].p);
        return true;
    case 1405:
        r->p = ((P(*)(D, D, I))fn)(a[0].d, a[1].d, a[2].i);
        return true;
    case 1406:
        r->p = ((P(*)(D, D, D))fn)(a[0].d, a[1].d, a[2].d);
        return true;
    case 1407:
        r->p = ((P(*)(D, D, B))fn)(a[0].d, a[1].d, a[2].b);
        return true;
    case 1408:
        r->p = ((P(*)(D, D, P))fn)(a[0].d, a[1].d, a[2].p);
        return true;
    case 1409:
        r->p = ((P(*)(D, B, I))fn)(a[0].d, a[1].b, a[2].i);
        return true;
    case 1410:
        r->p = ((P(*)(D, B, D))fn)(a[0].d, a[1].b, a[2].d);
        return true;
    case 1411:
        r->p = ((P(*)(D, B, B))fn)(a[0].d, a[1].b, a[2].b);
        return true;
    case 1412:
        r->p = ((P(*)(D, B, P))fn)(a[0].d, a[1].b, a[2].p);
        return true;
    case 1413:
        r->p = ((P(*)(D, P, I))fn)(a[0].d, a[1].p, a[2].i);
        return true;
    case 1414:
        r->p = ((P(*)(D, P, D))fn)(a[0].d, a[1].p, a[2].d);
        return true;
    case 1415:
        r->p = ((P(*)(D, P, B))fn)(a[0].d, a[1].p, a[2].b);
        return true;
    case 1416:
        r->p = ((P(*)(D, P, P))fn)(a[0].d, a[1].p, a[2].p);
        return true;
    case 1417:
        r->p = ((P(*)(B, I, I))fn)(a[0].b, a[1].i, a[2].i);
        return true;
    case 1418:
        r->p = ((P(*)(B, I, D))fn)(a[0].b, a[1].i, a[2].d);
        return true;
    case 1419:
        r->p = ((P(*)(B, I, B))fn)(a[0].b, a[1].i, a[2].b);
        return true;
    case 1420:
        r->p = ((P(*)(B, I, P))fn)(a[0].b, a[1].i, a[2].p);
        return true;
    case 1421:
        r->p = ((P(*)(B, D, I))fn)(a[0].b, a[1].d, a[2].i);
        return true;
    case 1422:
        r->p = ((P(*)(B, D, D))fn)(a[0].b, a[1].d, a[2].d);
        return true;
    case 1423:
        r->p = ((P(*)(B, D, B))fn)(a[0].b, a[1].d, a[2].b);
        return true;
    case 1424:
        r->p = ((P(*)(B, D, P))fn)(a[0].b, a[1].d, a[2].p);
        return true;
    case 1425:
        r->p = ((P(*)(B, B, I))fn)(a[0].b, a[1].b, a[2].i);
        return true;
    case 1426:
        r->p = ((P(*)(B, B, D))fn)(a[0].b, a[1].b, a[2].d);
        return true;
    case 1427:
        r->p = ((P(*)(B, B, B))fn)(a[0].b, a[1].b, a[2].b);
        return true;
    case 1428:
        r->p = ((P(*)(B, B, P))fn)(a[0].b, a[1].b, a[2].p);
        return true;
    case 1429:
        r->p = ((P(*)(B, P, I))fn)(a[0].b, a[1].p, a[2].i);
        return true;
    case 1430:
        r->p = ((P(*)(B, P, D))fn)(a[0].b, a[1].p, a[2].d);
        return true;
    case 1431:
        r->p = ((P(*)(B, P, B))fn)(a[0].b, a[1].p, a[2].b);
        return true;
    case 1432:
        r->p = ((P(*)(B, P, P))fn)(a[0].b, a[1].p, a[2].p);
        return true;
    case 1433:
        r->p = ((P(*)(P, I, I))fn)(a[0].p, a[1].i, a[2].i);
        return true;
    case 1434:
        r->p = ((P(*)(P, I, D))fn)(a[0].p, a[1].i, a[2].d);
        return true;
    case 1435:
        r->p = ((P(*)(P, I, B))fn)(a[0].p, a[1].i, a[2].b);
        return true;
    case 1436:
        r->p = ((P(*)(P, I, P))fn)(a[0].p, a[1].i, a[2].p);
        return true;
    case 1437:
        r->p = ((P(*)(P, D, I))fn)(a[0].p, a[1].d, a[2].i);
        return true;
    case 1438:
        r->p = ((P(*)(P, D, D))fn)(a[0].p, a[1].d, a[2].d);
        return true;
    case 1439:
        r->p = ((P(*)(P, D, B))fn)(a[0].p, a[1].d, a[2].b);
        return true;
    case 1440:
        r->p = ((P(*)(P, D, P))fn)(a[0].p, a[1].d, a[2].p);
        return true;
    case 1441:
        r->p = ((P(*)(P, B, I))fn)(a[0].p, a[1].b, a[2].i);
        return true;
    case 1442:
        r->p = ((P(*)(P, B, D))fn)(a[0].p, a[1].b, a[2].d);
        return true;
    case 1443:
        r->p = ((P(*)(P, B, B))fn)(a[0].p, a[1].b, a[2].b);
        return true;
    case 1444:
        r->p = ((P(*)(P, B, P))fn)(a[0].p, a[1].b, a[2].p);
        return true;
    case 1445:
        r->p = ((P(*)(P, P, I))fn)(a[0].p, a[1].p, a[2].i);
        return true;
    case 1446:
        r->p = ((P(*)(P, P, D))fn)(a[0].p, a[1].p, a[2].d);
        return true;
    case 1447:
        r->p = ((P(*)(P, P, B))fn)(a[0].p, a[1].p, a[2].b);
        return true;
    case 1448:
        r->p = ((P(*)(P, P, P))fn)(a[0].p, a[1].p, a[2].p);
        return true;
    case 1449:
        r->p = ((P(*)(I, I, I, I))fn)(a[0].i, a[1].i, a[2].i, a[3].i);
        return true;
    case 1450:
        r->p = ((P(*)(I, I, I, D))fn)(a[0].i, a[1].i, a[2].i, a[3].d);
        return true;
    case 1451:
        r->p = ((P(*)(I, I, I, B))fn)(a[0].i, a[1].i, a[2].i, a[3].b);
        return true;
    case 1452:
        r->p = ((P(*)(I, I, I, P))fn)(a[0].i, a[1].i, a[2].i, a[3].p);
        return true;
    case 1453:
        r->p = ((P(*)(I, I, D, I))fn)(a[0].i, a[1].i, a[2].d, a[3].i);
        return true;
    case 1454:
        r->p = ((P(*)(I, I, D, D))fn)(a[0].i, a[1].i, a[2].d, a[3].d);
        return true;
    case 1455:
        r->p = ((P(*)(I, I, D, B))fn)(a[0].i, a[1].i, a[2].d, a[3].b);
        return true;
    case 1456:
        r->p = ((P(*)(I, I, D, P))fn)(a[0].i, a[1].i, a[2].d, a[3].p);
        return true;
    case 1457:
        r->p = ((P(*)(I, I, B, I))fn)(a[0].i, a[1].i, a[2].b, a[3].i);
        return true;
    case 1458:
        r->p = ((P(*)(I, I, B, D))fn)(a[0].i, a[1].i, a[2].b, a[3].d);
        return true;
    case 1459:
        r->p = ((P(*)(I, I, B, B))fn)(a[0].i, a[1].i, a[2].b, a[3].b);
        return true;
    case 1460:
        r->p = ((P(*)(I, I, B, P))fn)(a[0].i, a[1].i, a[2].b, a[3].p);
        return true;
    case 1461:
        r->p = ((P(*)(I, I, P, I))fn)(a[0].i, a[1].i, a[2].p, a[3].i);
        return true;
    case 1462:
        r->p = ((P(*)(I, I, P, D))fn)(a[0].i, a[1].i, a[2].p, a[3].d);
        return true;
    case 1463:
        r->p = ((P(*)(I, I, P, B))fn)(a[0].i, a[1].i, a[2].p, a[3].b);
        return true;
    case 1464:
        r->p = ((P(*)(I, I, P, P))fn)(a[0].i, a[1].i, a[2].p, a[3].p);
        return true;
    case 1465:
        r->p = ((P(*)(I, D, I, I))fn)(a[0].i, a[1].d, a[2].i, a[3].i);
        return true;
    case 1466:
        r->p = ((P(*)(I, D, I, D))fn)(a[0].i, a[1].d, a[2].i, a[3].d);
        return true;
    case 1467:
        r->p = ((P(*)(I, D, I, B))fn)(a[0].i, a[1].d, a[2].i, a[3].b);
        return true;
    case 1468:
        r->p = ((P(*)(I, D, I, P))fn)(a[0].i, a[1].d, a[2].i, a[3].p);
        return true;
    case 1469:
        r->p = ((P(*)(I, D, D, I))fn)(a[0].i, a[1].d, a[2].d, a[3].i);
        return true;
    case 1470:
        r->p = ((P(*)(I, D, D, D))fn)(a[0].i, a[1].d, a[2].d, a[3].d);
        return true;
    case 1471:
        r->p = ((P(*)(I, D, D, B))fn)(a[0].i, a[1].d, a[2].d, a[3].b);
        return true;
    case 1472:
        r->p = ((P(*)(I, D, D, P))fn)(a[0].i, a[1].d, a[2].d, a[3].p);
        return true;
    case 1473:
        r->p = ((P(*)(I, D, B, I))fn)(a[0].i, a[1].d, a[2].b, a[3].i);
        return true;
    case 1474:
        r->p = ((P(*)(I, D, B, D))fn)(a[0].i, a[1].d, a[2].b, a[3].d);
        return true;
    case 1475:
        r->p = ((P(*)(I, D, B, B))fn)(a[0].i, a[1].d, a[2].b, a[3].b);
        return true;
    case 1476:
        r->p = ((P(*)(I, D, B, P))fn)(a[0].i, a[1].d, a[2].b, a[3].p);
        return true;
    case 1477:
        r->p = ((P(*)(I, D, P, I))fn)(a[0].i, a[1].d, a[2].p, a[3].i);
        return true;
    case 1478:
        r->p = ((P(*)(I, D, P, D))fn)(a[0].i, a[1].d, a[2].p, a[3].d);
        return true;
    case 1479:
        r->p = ((P(*)(I, D, P, B))fn)(a[0].i, a[1].d, a[2].p, a[3].b);
        return true;
    case 1480:
        r->p = ((P(*)(I, D, P, P))fn)(a[0].i, a[1].d, a[2].p, a[3].p);
        return true;
    case 1481:
        r->p = ((P(*)(I, B, I, I))fn)(a[0].i, a[1].b, a[2].i, a[3].i);
        return true;
    case 1482:
        r->p = ((P(*)(I, B, I, D))fn)(a[0].i, a[1].b, a[2].i, a[3].d);
        return true;
    case 1483:
        r->p = ((P(*)(I, B, I, B))fn)(a[0].i, a[1].b, a[2].i, a[3].b);
        return true;
    case 1484:
        r->p = ((P(*)(I, B, I, P))fn)(a[0].i, a[1].b, a[2].i, a[3].p);
        return true;
    case 1485:
        r->p = ((P(*)(I, B, D, I))fn)(a[0].i, a[1].b, a[2].d, a[3].i);
        return true;
    case 1486:
        r->p = ((P(*)(I, B, D, D))fn)(a[0].i, a[1].b, a[2].d, a[3].d);
        return true;
    case 1487:
        r->p = ((P(*)(I, B, D, B))fn)(a[0].i, a[1].b, a[2].d, a[3].b);
        return true;
    case 1488:
        r->p = ((P(*)(I, B, D, P))fn)(a[0].i, a[1].b, a[2].d, a[3].p);
        return true;
    case 1489:
        r->p = ((P(*)(I, B, B, I))fn)(a[0].i, a[1].b, a[2].b, a[3].i);
        return true;
    case 1490:
        r->p = ((P(*)(I, B, B, D))fn)(a[0].i, a[1].b, a[2].b, a[3].d);
        return true;
    case 1491:
        r->p = ((P(*)(I, B, B, B))fn)(a[0].i, a[1].b, a[2].b, a[3].b);
        return true;
    case 1492:
        r->p = ((P(*)(I, B, B, P))fn)(a[0].i, a[1].b, a[2].b, a[3].p);
        return true;
    case 1493:
        r->p = ((P(*)(I, B, P, I))fn)(a[0].i, a[1].b, a[2].p, a[3].i);
        return true;
    case 1494:
        r->p = ((P(*)(I, B, P, D))fn)(a[0].i, a[1].b, a[2].p, a[3].d);
        return true;
    case 1495:
        r->p = ((P(*)(I, B, P, B))fn)(a[0].i, a[1].b, a[2].p, a[3].b);
        return true;
    case 1496:
        r->p = ((P(*)(I, B, P, P))fn)(a[0].i, a[1].b, a[2].p, a[3].p);
        return true;
    case 1497:
        r->p = ((P(*)(I, P, I, I))fn)(a[0].i, a[1].p, a[2].i, a[3].i);
        return true;
    case 1498:
        r->p = ((P(*)(I, P, I, D))fn)(a[0].i, a[1].p, a[2].i, a[3].d);
        return true;
    case 1499:
        r->p = ((P(*)(I, P, I, B))fn)(a[0].i, a[1].p, a[2].i, a[3].b);
        return true;
    case 1500:
        r->p = ((P(*)(I, P, I, P))fn)(a[0].i, a[1].p, a[2].i, a[3].p);
        return true;
    case 1501:
        r->p = ((P(*)(I, P, D, I))fn)(a[0].i, a[1].p, a[2].d, a[3].i);
        return true;
    case 1502:
        r->p = ((P(*)(I, P, D, D))fn)(a[0].i, a[1].p, a[2].d, a[3].d);
        return true;
    case 1503:
        r->p = ((P(*)(I, P, D, B))fn)(a[0].i, a[1].p, a[2].d, a[3].b);
        return true;
    case 1504:
        r->p = ((P(*)(I, P, D, P))fn)(a[0].i, a[1].p, a[2].d, a[3].p);
        return true;
    case 1505:
        r->p = ((P(*)(I, P, B, I))fn)(a[0].i, a[1].p, a[2].b, a[3].i);
        return true;
    case 1506:
        r->p = ((P(*)(I, P, B, D))fn)(a[0].i, a[1].p, a[2].b, a[3].d);
        return true;
    case 1507:
        r->p = ((P(*)(I, P, B, B))fn)(a[0].i, a[1].p, a[2].b, a[3].b);
        return true;
    case 1508:
        r->p = ((P(*)(I, P, B, P))fn)(a[0].i, a[1].p, a[2].b, a[3].p);
        return true;
    case 1509:
        r->p = ((P(*)(I, P, P, I))fn)(a[0].i, a[1].p, a[2].p, a[3].i);
        return true;
    case 1510:
        r->p = ((P(*)(I, P, P, D))fn)(a[0].i, a[1].p, a[2].p, a[3].d);
        return true;
    case 1511:
        r->p = ((P(*)(I, P, P, B))fn)(a[0].i, a[1].p, a[2].p, a[3].b);
        return true;
    case 1512:
        r->p = ((P(*)(I, P, P, P))fn)(a[0].i, a[1].p, a[2].p, a[3].p);
        return true;
    case 1513:
        r->p = ((P(*)(D, I, I, I))fn)(a[0].d, a[1].i, a[2].i, a[3].i);
        return true;
    case 1514:
        r->p = ((P(*)(D, I, I, D))fn)(a[0].d, a[1].i, a[2].i, a[3].d);
        return true;
    case 1515:
        r->p = ((P(*)(D, I, I, B))fn)(a[0].d, a[1].i, a[2].i, a[3].b);
        return true;
    case 1516:
        r->p = ((P(*)(D, I, I, P))fn)(a[0].d, a[1].i, a[2].i, a[3].p);
        return true;
    case 1517:
        r->p = ((P(*)(D, I, D, I))fn)(a[0].d, a[1].i, a[2].d, a[3].i);
        return true;
    case 1518:
        r->p = ((P(*)(D, I, D, D))fn)(a[0].d, a[1].i, a[2].d, a[3].d);
        return true;
    case 1519:
        r->p = ((P(*)(D, I, D, B))fn)(a[0].d, a[1].i, a[2].d, a[3].b);
        return true;
    case 1520:
        r->p = ((P(*)(D, I, D, P))fn)(a[0].d, a[1].i, a[2].d, a[3].p);
        return true;
    case 1521:
        r->p = ((P(*)(D, I, B, I))fn)(a[0].d, a[1].i, a[2].b, a[3].i);
        return true;
    case 1522:
        r->p = ((P(*)(D, I, B, D))fn)(a[0].d, a[1].i, a[2].b, a[3].d);
        return true;
    case 1523:
        r->p = ((P(*)(D, I, B, B))fn)(a[0].d, a[1].i, a[2].b, a[3].b);
        return true;
    case 1524:
        r->p = ((P(*)(D, I, B, P))fn)(a[0].d, a[1].i, a[2].b, a[3].p);
        return true;
    case 1525:
        r->p = ((P(*)(D, I, P, I))fn)(a[0].d, a[1].i, a[2].p, a[3].i);
        return true;
    case 1526:
        r->p = ((P(*)(D, I, P, D))fn)(a[0].d, a[1].i, a[2].p, a[3].d);
        return true;
    case 1527:
        r->p = ((P(*)(D, I, P, B))fn)(a[0].d, a[1].i, a[2].p, a[3].b);
        return true;
    case 1528:
        r->p = ((P(*)(D, I, P, P))fn)(a[0].d, a[1].i, a[2].p, a[3].p);
        return true;
    case 1529:
        r->p = ((P(*)(D, D, I, I))fn)(a[0].d, a[1].d, a[2].i, a[3].i);
        return true;
    case 1530:
        r->p = ((P(*)(D, D, I, D))fn)(a[0].d, a[1].d, a[2].i, a[3].d);
        return true;
    case 1531:
        r->p = ((P(*)(D, D, I, B))fn)(a[0].d, a[1].d, a[2].i, a[3].b);
        return true;
    case 1532:
        r->p = ((P(*)(D, D, I, P))fn)(a[0].d, a[1].d, a[2].i, a[3].p);
        return true;
    case 1533:
        r->p = ((P(*)(D, D, D, I))fn)(a[0].d, a[1].d, a[2].d, a[3].i);
        return true;
    case 1534:
        r->p = ((P(*)(D, D, D, D))fn)(a[0].d, a[1].d, a[2].d, a[3].d);
        return true;
    case 1535:
        r->p = ((P(*)(D, D, D, B))fn)(a[0].d, a[1].d, a[2].d, a[3].b);
        return true;
    case 1536:
        r->p = ((P(*)(D, D, D, P))fn)(a[0].d, a[1].d, a[2].d, a[3].p);
        return true;
    case 1537:
        r->p = ((P(*)(D, D, B, I))fn)(a[0].d, a[1].d, a[2].b, a[3].i);
        return true;
    case 1538:
        r->p = ((P(*)(D, D, B, D))fn)(a[0].d, a[1].d, a[2].b, a[3].d);
        return true;
    case 1539:
        r->p = ((P(*)(D, D, B, B))fn)(a[0].d, a[1].d, a[2].b, a[3].b);
        return true;
    case 1540:
        r->p = ((P(*)(D, D, B, P))fn)(a[0].d, a[1].d, a[2].b, a[3].p);
        return true;
    case 1541:
        r->p = ((P(*)(D, D, P, I))fn)(a[0].d, a[1].d, a[2].p, a[3].i);
        return true;
    case 1542:
        r->p = ((P(*)(D, D, P, D))fn)(a[0].d, a[1].d, a[2].p, a[3].d);
        return true;
    case 1543:
        r->p = ((P(*)(D, D, P, B))fn)(a[0].d, a[1].d, a[2].p, a[3].b);
        return true;
    case 1544:
        r->p = ((P(*)(D, D, P, P))fn)(a[0].d, a[1].d, a[2].p, a[3].p);
        return true;
    case 1545:
        r->p = ((P(*)(D, B, I, I))fn)(a[0].d, a[1].b, a[2].i, a[3].i);
        return true;
    case 1546:
        r->p = ((P(*)(D, B, I, D))fn)(a[0].d, a[1].b, a[2].i, a[3].d);
        return true;
    case 1547:
        r->p = ((P(*)(D, B, I, B))fn)(a[0].d, a[1].b, a[2].i, a[3].b);
        return true;
    case 1548:
        r->p = ((P(*)(D, B, I, P))fn)(a[0].d, a[1].b, a[2].i, a[3].p);
        return true;
    case 1549:
        r->p = ((P(*)(D, B, D, I))fn)(a[0].d, a[1].b, a[2].d, a[3].i);
        return true;
    case 1550:
        r->p = ((P(*)(D, B, D, D))fn)(a[0].d, a[1].b, a[2].d, a[3].d);
        return true;
    case 1551:
        r->p = ((P(*)(D, B, D, B))fn)(a[0].d, a[1].b, a[2].d, a[3].b);
        return true;
    case 1552:
        r->p = ((P(*)(D, B, D, P))fn)(a[0].d, a[1].b, a[2].d, a[3].p);
        return true;
    case 1553:
        r->p = ((P(*)(D, B, B, I))fn)(a[0].d, a[1].b, a[2].b, a[3].i);
        return true;
    case 1554:
        r->p = ((P(*)(D, B, B, D))fn)(a[0].d, a[1].b, a[2].b, a[3].d);
        return true;
    case 1555:
        r->p = ((P(*)(D, B, B, B))fn)(a[0].d, a[1].b, a[2].b, a[3].b);
        return true;
    case 1556:
        r->p = ((P(*)(D, B, B, P))fn)(a[0].d, a[1].b, a[2].b, a[3].p);
        return true;
    case 1557:
        r->p = ((P(*)(D, B, P, I))fn)(a[0].d, a[1].b, a[2].p, a[3].i);
        return true;
    case 1558:
        r->p = ((P(*)(D, B, P, D))fn)(a[0].d, a[1].b, a[2].p, a[3].d);
        return true;
    case 1559:
        r->p = ((P(*)(D, B, P, B))fn)(a[0].d, a[1].b, a[2].p, a[3].b);
        return true;
    case 1560:
        r->p = ((P(*)(D, B, P, P))fn)(a[0].d, a[1].b, a[2].p, a[3].p);
        return true;
    case 1561:
        r->p = ((P(*)(D, P, I, I))fn)(a[0].d, a[1].p, a[2].i, a[3].i);
        return true;
    case 1562:
        r->p = ((P(*)(D, P, I, D))fn)(a[0].d, a[1].p, a[2].i, a[3].d);
        return true;
    case 1563:
        r->p = ((P(*)(D, P, I, B))fn)(a[0].d, a[1].p, a[2].i, a[3].b);
        return true;
    case 1564:
        r->p = ((P(*)(D, P, I, P))fn)(a[0].d, a[1].p, a[2].i, a[3].p);
        return true;
    case 1565:
        r->p = ((P(*)(D, P, D, I))fn)(a[0].d, a[1].p, a[2].d, a[3].i);
        return true;
    case 1566:
        r->p = ((P(*)(D, P, D, D))fn)(a[0].d, a[1].p, a[2].d, a[3].d);
        return true;
    case 1567:
        r->p = ((P(*)(D, P, D, B))fn)(a[0].d, a[1].p, a[2].d, a[3].b);
        return true;
    case 1568:
        r->p = ((P(*)(D, P, D, P))fn)(a[0].d, a[1].p, a[2].d, a[3].p);
        return true;
    case 1569:
        r->p = ((P(*)(D, P, B, I))fn)(a[0].d, a[1].p, a[2].b, a[3].i);
        return true;
    case 1570:
        r->p = ((P(*)(D, P, B, D))fn)(a[0].d, a[1].p, a[2].b, a[3].d);
        return true;
    case 1571:
        r->p = ((P(*)(D, P, B, B))fn)(a[0].d, a[1].p, a[2].b, a[3].b);
        return true;
    case 1572:
        r->p = ((P(*)(D, P, B, P))fn)(a[0].d, a[1].p, a[2].b, a[3].p);
        return true;
    case 1573:
        r->p = ((P(*)(D, P, P, I))fn)(a[0].d, a[1].p, a[2].p, a[3].i);
        return true;
    case 1574:
        r->p = ((P(*)(D, P, P, D))fn)(a[0].d, a[1].p, a[2].p, a[3].d);
        return true;
    case 1575:
        r->p = ((P(*)(D, P, P, B))fn)(a[0].d, a[1].p, a[2].p, a[3].b);
        return true;
    case 1576:
        r->p = ((P(*)(D, P, P, P))fn)(a[0].d, a[1].p, a[2].p, a[3].p);
        return true;
    case 1577:
        r->p = ((P(*)(B, I, I, I))fn)(a[0].b, a[1].i, a[2].i, a[3].i);
        return true;
    case 1578:
        r->p = ((P(*)(B, I, I, D))fn)(a[0].b, a[1].i, a[2].i, a[3].d);
        return true;
    case 1579:
        r->p = ((P(*)(B, I, I, B))fn)(a[0].b, a[1].i, a[2].i, a[3].b);
        return true;
    case 1580:
        r->p = ((P(*)(B, I, I, P))fn)(a[0].b, a[1].i, a[2].i, a[3].p);
        return true;
    case 1581:
        r->p = ((P(*)(B, I, D, I))fn)(a[0].b, a[1].i, a[2].d, a[3].i);
        return true;
    case 1582:
        r->p = ((P(*)(B, I, D, D))fn)(a[0].b, a[1].i, a[2].d, a[3].d);
        return true;
    case 1583:
        r->p = ((P(*)(B, I, D, B))fn)(a[0].b, a[1].i, a[2].d, a[3].b);
        return true;
    case 1584:
        r->p = ((P(*)(B, I, D, P))fn)(a[0].b, a[1].i, a[2].d, a[3].p);
        return true;
    case 1585:
        r->p = ((P(*)(B, I, B, I))fn)(a[0].b, a[1].i, a[2].b, a[3].i);
        return true;
    case 1586:
        r->p = ((P(*)(B, I, B, D))fn)(a[0].b, a[1].i, a[2].b, a[3].d);
        return true;
    case 1587:
        r->p = ((P(*)(B, I, B, B))fn)(a[0].b, a[1].i, a[2].b, a[3].b);
        return true;
    case 1588:
        r->p = ((P(*)(B, I, B, P))fn)(a[0].b, a[1].i, a[2].b, a[3].p);
        return true;
    case 1589:
        r->p = ((P(*)(B, I, P, I))fn)(a[0].b, a[1].i, a[2].p, a[3].i);
        return true;
    case 1590:
        r->p = ((P(*)(B, I, P, D))fn)(a[0].b, a[1].i, a[2].p, a[3].d);
        return true;
    case 1591:
        r->p = ((P(*)(B, I, P, B))fn)(a[0].b, a[1].i, a[2].p, a[3].b);
        return true;
    case 1592:
        r->p = ((P(*)(B, I, P, P))fn)(a[0].b, a[1].i, a[2].p, a[3].p);
        return true;
    case 1593:
        r->p = ((P(*)(B, D, I, I))fn)(a[0].b, a[1].d, a[2].i, a[3].i);
        return true;
    case 1594:
        r->p = ((P(*)(B, D, I, D))fn)(a[0].b, a[1].d, a[2].i, a[3].d);
        return true;
    case 1595:
        r->p = ((P(*)(B, D, I, B))fn)(a[0].b, a[1].d, a[2].i, a[3].b);
        return true;
    case 1596:
        r->p = ((P(*)(B, D, I, P))fn)(a[0].b, a[1].d, a[2].i, a[3].p);
        return true;
    case 1597:
        r->p = ((P(*)(B, D, D, I))fn)(a[0].b, a[1].d, a[2].d, a[3].i);
        return true;
    case 1598:
        r->p = ((P(*)(B, D, D, D))fn)(a[0].b, a[1].d, a[2].d, a[3].d);
        return true;
    case 1599:
        r->p = ((P(*)(B, D, D, B))fn)(a[0].b, a[1].d, a[2].d, a[3].b);
        return true;
    case 1600:
        r->p = ((P(*)(B, D, D, P))fn)(a[0].b, a[1].d, a[2].d, a[3].p);
        return true;
    case 1601:
        r->p = ((P(*)(B, D, B, I))fn)(a[0].b, a[1].d, a[2].b, a[3].i);
        return true;
    case 1602:
        r->p = ((P(*)(B, D, B, D))fn)(a[0].b, a[1].d, a[2].b, a[3].d);
        return true;
    case 1603:
        r->p = ((P(*)(B, D, B, B))fn)(a[0].b, a[1].d, a[2].b, a[3].b);
        return true;
    case 1604:
        r->p = ((P(*)(B, D, B, P))fn)(a[0].b, a[1].d, a[2].b, a[3].p);
        return true;
    case 1605:
        r->p = ((P(*)(B, D, P, I))fn)(a[0].b, a[1].d, a[2].p, a[3].i);
        return true;
    case 1606:
        r->p = ((P(*)(B, D, P, D))fn)(a[0].b, a[1].d, a[2].p, a[3].d);
        return true;
    case 1607:
        r->p = ((P(*)(B, D, P, B))fn)(a[0].b, a[1].d, a[2].p, a[3].b);
        return true;
    case 1608:
        r->p = ((P(*)(B, D, P, P))fn)(a[0].b, a[1].d, a[2].p, a[3].p);
        return true;
    case 1609:
        r->p = ((P(*)(B, B, I, I))fn)(a[0].b, a[1].b, a[2].i, a[3].i);
        return true;
    case 1610:
        r->p = ((P(*)(B, B, I, D))fn)(a[0].b, a[1].b, a[2].i, a[3].d);
        return true;
    case 1611:
        r->p = ((P(*)(B, B, I, B))fn)(a[0].b, a[1].b, a[2].i, a[3].b);
        return true;
    case 1612:
        r->p = ((P(*)(B, B, I, P))fn)(a[0].b, a[1].b, a[2].i, a[3].p);
        return true;
    case 1613:
        r->p = ((P(*)(B, B, D, I))fn)(a[0].b, a[1].b, a[2].d, a[3].i);
        return true;
    case 1614:
        r->p = ((P(*)(B, B, D, D))fn)(a[0].b, a[1].b, a[2].d, a[3].d);
        return true;
    case 1615:
        r->p = ((P(*)(B, B, D, B))fn)(a[0].b, a[1].b, a[2].d, a[3].b);
        return true;
    case 1616:
        r->p = ((P(*)(B, B, D, P))fn)(a[0].b, a[1].b, a[2].d, a[3].p);
        return true;
    case 1617:
        r->p = ((P(*)(B, B, B, I))fn)(a[0].b, a[1].b, a[2].b, a[3].i);
        return true;
    case 1618:
        r->p = ((P(*)(B, B, B, D))fn)(a[0].b, a[1].b, a[2].b, a[3].d);
        return true;
    case 1619:
        r->p = ((P(*)(B, B, B, B))fn)(a[0].b, a[1].b, a[2].b, a[3].b);
        return true;
    case 1620:
        r->p = ((P(*)(B, B, B, P))fn)(a[0].b, a[1].b, a[2].b, a[3].p);
        return true;
    case 1621:
        r->p = ((P(*)(B, B, P, I))fn)(a[0].b, a[1].b, a[2].p, a[3].i);
        return true;
    case 1622:
        r->p = ((P(*)(B, B, P, D))fn)(a[0].b, a[1].b, a[2].p, a[3].d);
        return true;
    case 1623:
        r->p = ((P(*)(B, B, P, B))fn)(a[0].b, a[1].b, a[2].p, a[3].b);
        return true;
    case 1624:
        r->p = ((P(*)(B, B, P, P))fn)(a[0].b, a[1].b, a[2].p, a[3].p);
        return true;
    case 1625:
        r->p = ((P(*)(B, P, I, I))fn)(a[0].b, a[1].p, a[2].i, a[3].i);
        return true;
    case 1626:
        r->p = ((P(*)(B, P, I, D))fn)(a[0].b, a[1].p, a[2].i, a[3].d);
        return true;
    case 1627:
        r->p = ((P(*)(B, P, I, B))fn)(a[0].b, a[1].p, a[2].i, a[3].b);
        return true;
    case 1628:
        r->p = ((P(*)(B, P, I, P))fn)(a[0].b, a[1].p, a[2].i, a[3].p);
        return true;
    case 1629:
        r->p = ((P(*)(B, P, D, I))fn)(a[0].b, a[1].p, a[2].d, a[3].i);
        return true;
    case 1630:
        r->p = ((P(*)(B, P, D, D))fn)(a[0].b, a[1].p, a[2].d, a[3].d);
        return true;
    case 1631:
        r->p = ((P(*)(B, P, D, B))fn)(a[0].b, a[1].p, a[2].d, a[3].b);
        return true;
    case 1632:
        r->p = ((P(*)(B, P, D, P))fn)(a[0].b, a[1].p, a[2].d, a[3].p);
        return true;
    case 1633:
        r->p = ((P(*)(B, P, B, I))fn)(a[0].b, a[1].p, a[2].b, a[3].i);
        return true;
    case 1634:
        r->p = ((P(*)(B, P, B, D))fn)(a[0].b, a[1].p, a[2].b, a[3].d);
        return true;
    case 1635:
        r->p = ((P(*)(B, P, B, B))fn)(a[0].b, a[1].p, a[2].b, a[3].b);
        return true;
    case 1636:
        r->p = ((P(*)(B, P, B, P))fn)(a[0].b, a[1].p, a[2].b, a[3].p);
        return true;
    case 1637:
        r->p = ((P(*)(B, P, P, I))fn)(a[0].b, a[1].p, a[2].p, a[3].i);
        return true;
    case 1638:
        r->p = ((P(*)(B, P, P, D))fn)(a[0].b, a[1].p, a[2].p, a[3].d);
        return true;
    case 1639:
        r->p = ((P(*)(B, P, P, B))fn)(a[0].b, a[1].p, a[2].p, a[3].b);
        return true;
    case 1640:
        r->p = ((P(*)(B, P, P, P))fn)(a[0].b, a[1].p, a[2].p, a[3].p);
        return true;
    case 1641:
        r->p = ((P(*)(P, I, I, I))fn)(a[0].p, a[1].i, a[2].i, a[3].i);
        return true;
    case 1642:
        r->p = ((P(*)(P, I, I, D))fn)(a[0].p, a[1].i, a[2].i, a[3].d);
        return true;
    case 1643:
        r->p = ((P(*)(P, I, I, B))fn)(a[0].p, a[1].i, a[2].i, a[3].b);
        return true;
    case 1644:
        r->p = ((P(*)(P, I, I, P))fn)(a[0].p, a[1].i, a[2].i, a[3].p);
        return true;
    case 1645:
        r->p = ((P(*)(P, I, D, I))fn)(a[0].p, a[1].i, a[2].d, a[3].i);
        return true;
    case 1646:
        r->p = ((P(*)(P, I, D, D))fn)(a[0].p, a[1].i, a[2].d, a[3].d);
        return true;
    case 1647:
        r->p = ((P(*)(P, I, D, B))fn)(a[0].p, a[1].i, a[2].d, a[3].b);
        return true;
    case 1648:
        r->p = ((P(*)(P, I, D, P))fn)(a[0].p, a[1].i, a[2].d, a[3].p);
        return true;
    case 1649:
        r->p = ((P(*)(P, I, B, I))fn)(a[0].p, a[1].i, a[2].b, a[3].i);
        return true;
    case 1650:
        r->p = ((P(*)(P, I, B, D))fn)(a[0].p, a[1].i, a[2].b, a[3].d);
        return true;
    case 1651:
        r->p = ((P(*)(P, I, B, B))fn)(a[0].p, a[1].i, a[2].b, a[3].b);
        return true;
    case 1652:
        r->p = ((P(*)(P, I, B, P))fn)(a[0].p, a[1].i, a[2].b, a[3].p);
        return true;
    case 1653:
        r->p = ((P(*)(P, I, P, I))fn)(a[0].p, a[1].i, a[2].p, a[3].i);
        return true;
    case 1654:
        r->p = ((P(*)(P, I, P, D))fn)(a[0].p, a[1].i, a[2].p, a[3].d);
        return true;
    case 1655:
        r->p = ((P(*)(P, I, P, B))fn)(a[0].p, a[1].i, a[2].p, a[3].b);
        return true;
    case 1656:
        r->p = ((P(*)(P, I, P, P))fn)(a[0].p, a[1].i, a[2].p, a[3].p);
        return true;
    case 1657:
        r->p = ((P(*)(P, D, I, I))fn)(a[0].p, a[1].d, a[2].i, a[3].i);
        return true;
    case 1658:
        r->p = ((P(*)(P, D, I, D))fn)(a[0].p, a[1].d, a[2].i, a[3].d);
        return true;
    case 1659:
        r->p = ((P(*)(P, D, I, B))fn)(a[0].p, a[1].d, a[2].i, a[3].b);
        return true;
    case 1660:
        r->p = ((P(*)(P, D, I, P))fn)(a[0].p, a[1].d, a[2].i, a[3].p);
        return true;
    case 1661:
        r->p = ((P(*)(P, D, D, I))fn)(a[0].p, a[1].d, a[2].d, a[3].i);
        return true;
    case 1662:
        r->p = ((P(*)(P, D, D, D))fn)(a[0].p, a[1].d, a[2].d, a[3].d);
        return true;
    case 1663:
        r->p = ((P(*)(P, D, D, B))fn)(a[0].p, a[1].d, a[2].d, a[3].b);
        return true;
    case 1664:
        r->p = ((P(*)(P, D, D, P))fn)(a[0].p, a[1].d, a[2].d, a[3].p);
        return true;
    case 1665:
        r->p = ((P(*)(P, D, B, I))fn)(a[0].p, a[1].d, a[2].b, a[3].i);
        return true;
    case 1666:
        r->p = ((P(*)(P, D, B, D))fn)(a[0].p, a[1].d, a[2].b, a[3].d);
        return true;
    case 1667:
        r->p = ((P(*)(P, D, B, B))fn)(a[0].p, a[1].d, a[2].b, a[3].b);
        return true;
    case 1668:
        r->p = ((P(*)(P, D, B, P))fn)(a[0].p, a[1].d, a[2].b, a[3].p);
        return true;
    case 1669:
        r->p = ((P(*)(P, D, P, I))fn)(a[0].p, a[1].d, a[2].p, a[3].i);
        return true;
    case 1670:
        r->p = ((P(*)(P, D, P, D))fn)(a[0].p, a[1].d, a[2].p, a[3].d);
        return true;
    case 1671:
        r->p = ((P(*)(P, D, P, B))fn)(a[0].p, a[1].d, a[2].p, a[3].b);
        return true;
    case 1672:
        r->p = ((P(*)(P, D, P, P))fn)(a[0].p, a[1].d, a[2].p, a[3].p);
        return true;
    case 1673:
        r->p = ((P(*)(P, B, I, I))fn)(a[0].p, a[1].b, a[2].i, a[3].i);
        return true;
    case 1674:
        r->p = ((P(*)(P, B, I, D))fn)(a[0].p, a[1].b, a[2].i, a[3].d);
        return true;
    case 1675:
        r->p = ((P(*)(P, B, I, B))fn)(a[0].p, a[1].b, a[2].i, a[3].b);
        return true;
    case 1676:
        r->p = ((P(*)(P, B, I, P))fn)(a[0].p, a[1].b, a[2].i, a[3].p);
        return true;
    case 1677:
        r->p = ((P(*)(P, B, D, I))fn)(a[0].p, a[1].b, a[2].d, a[3].i);
        return true;
    case 1678:
        r->p = ((P(*)(P, B, D, D))fn)(a[0].p, a[1].b, a[2].d, a[3].d);
        return true;
    case 1679:
        r->p = ((P(*)(P, B, D, B))fn)(a[0].p, a[1].b, a[2].d, a[3].b);
        return true;
    case 1680:
        r->p = ((P(*)(P, B, D, P))fn)(a[0].p, a[1].b, a[2].d, a[3].p);
        return true;
    case 1681:
        r->p = ((P(*)(P, B, B, I))fn)(a[0].p, a[1].b, a[2].b, a[3].i);
        return true;
    case 1682:
        r->p = ((P(*)(P, B, B, D))fn)(a[0].p, a[1].b, a[2].b, a[3].d);
        return true;
    case 1683:
        r->p = ((P(*)(P, B, B, B))fn)(a[0].p, a[1].b, a[2].b, a[3].b);
        return true;
    case 1684:
        r->p = ((P(*)(P, B, B, P))fn)(a[0].p, a[1].b, a[2].b, a[3].p);
        return true;
    case 1685:
        r->p = ((P(*)(P, B, P, I))fn)(a[0].p, a[1].b, a[2].p, a[3].i);
        return true;
    case 1686:
        r->p = ((P(*)(P, B, P, D))fn)(a[0].p, a[1].b, a[2].p, a[3].d);
        return true;
    case 1687:
        r->p = ((P(*)(P, B, P, B))fn)(a[0].p, a[1].b, a[2].p, a[3].b);
        return true;
    case 1688:
        r->p = ((P(*)(P, B, P, P))fn)(a[0].p, a[1].b, a[2].p, a[3].p);
        return true;
    case 1689:
        r->p = ((P(*)(P, P, I, I))fn)(a[0].p, a[1].p, a[2].i, a[3].i);
        return true;
    case 1690:
        r->p = ((P(*)(P, P, I, D))fn)(a[0].p, a[1].p, a[2].i, a[3].d);
        return true;
    case 1691:
        r->p = ((P(*)(P, P, I, B))fn)(a[0].p, a[1].p, a[2].i, a[3].b);
        return true;
    case 1692:
        r->p = ((P(*)(P, P, I, P))fn)(a[0].p, a[1].p, a[2].i, a[3].p);
        return true;
    case 1693:
        r->p = ((P(*)(P, P, D, I))fn)(a[0].p, a[1].p, a[2].d, a[3].i);
        return true;
    case 1694:
        r->p = ((P(*)(P, P, D, D))fn)(a[0].p, a[1].p, a[2].d, a[3].d);
        return true;
    case 1695:
        r->p = ((P(*)(P, P, D, B))fn)(a[0].p, a[1].p, a[2].d, a[3].b);
        return true;
    case 1696:
        r->p = ((P(*)(P, P, D, P))fn)(a[0].p, a[1].p, a[2].d, a[3].p);
        return true;
    case 1697:
        r->p = ((P(*)(P, P, B, I))fn)(a[0].p, a[1].p, a[2].b, a[3].i);
        return true;
    case 1698:
        r->p = ((P(*)(P, P, B, D))fn)(a[0].p, a[1].p, a[2].b, a[3].d);
        return true;
    case 1699:
        r->p = ((P(*)(P, P, B, B))fn)(a[0].p, a[1].p, a[2].b, a[3].b);
        return true;
    case 1700:
        r->p = ((P(*)(P, P, B, P))fn)(a[0].p, a[1].p, a[2].b, a[3].p);
        return true;
    case 1701:
        r->p = ((P(*)(P, P, P, I))fn)(a[0].p, a[1].p, a[2].p, a[3].i);
        return true;
    case 1702:
        r->p = ((P(*)(P, P, P, D))fn)(a[0].p, a[1].p, a[2].p, a[3].d);
        return true;
    case 1703:
        r->p = ((P(*)(P, P, P, B))fn)(a[0].p, a[1].p, a[2].p, a[3].b);
        return true;
    case 1704:
        r->p = ((P(*)(P, P, P, P))fn)(a[0].p, a[1].p, a[2].p, a[3].p);
        return true;
    default:
        (void)a;
        (void)r;
        return false;
    }
}
