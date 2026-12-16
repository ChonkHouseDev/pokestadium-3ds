#include "fragment62.h"
#include "src/373A0.h"
#include "src/3D140.h"
#include "src/49790.h"
#include "src/4BDC0.h"

static f32 D_84390120;
f32 D_84390124;
f32 D_84390128;
static f32 D_8439012C;
static f32 D_84390130;
u8 D_84390134;
static s32 D_84390138;
static s32 D_8439013C;
static s32 pad_D_84390140;
static u16 D_84390144;
static Controller* D_84390148;
static Controller* D_8439014C;
static Controller D_84390150;
s32 D_84390174;
unk_D_84390178 D_84390178;

static u8 D_84385750[] = {
    0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x80,
};

void func_8430CC20(void) {
    D_8439012C = D_800AE540.unk_11EF * 0x1E;
    D_84390130 = D_800AE540.unk_11EE * 0x708;
    D_84390128 = D_800AE540.unk_11EE * 0x708;
}

void func_8430CC84(void) {
    s32 tmp = (s32)(D_84390128 / 30.0f) * 0x1E;

    D_84390128 = tmp;
}

s32 func_8430CCC8(void) {
    if (D_84390128 == 0.0f) {
        return 1;
    }

    D_84390128 -= 1.0f;
    return 0;
}

s32 func_8430CD0C(void) {
    if (D_800AE540.unk_11ED == 0) {
        return 0;
    }

    if ((((s32)D_84390128 % 30) == 0) && (D_84390128 != 0.0f)) {
        func_800367A0(0x3E, 0, 0);
    }

    if (D_84390128 == 0.0f) {
        return 1;
    }
    return 0;
}

s32 func_8430CDAC(s32 arg0, s32 arg1) {
    s32 temp_v0 = arg0 * 0x30;

    if (temp_v0 < (arg1 * 0xA)) {
        return 1;
    }

    if (temp_v0 < (arg1 * 0x1B)) {
        return 2;
    }

    return 3;
}

s32 func_8430CE00(void) {
    unk_func_80026268_arg0* ptr;
    s32 i;
    s32 var_s3 = 0;
    s32 var_s4 = 0;
    s32 var_s5 = 0;
    s32 var_s6 = 0;

    for (i = 0; i < func_84307EC4(D_84390010[0]); i++) {
        ptr = &D_84390010[0]->unk_724->unk_01C[i];
        if (ptr->unk_02 != 0) {
            var_s3++;
        }
    }

    for (i = 0; i < func_84307EC4(D_84390010[1]); i++) {
        ptr = &D_84390010[1]->unk_724->unk_01C[i];
        if (ptr->unk_02 != 0) {
            var_s4++;
        }
    }

    if (var_s3 != var_s4) {
        if (var_s4 < var_s3) {
            return 1;
        }
        return 2;
    }

    for (i = 0; i < func_84307EC4(D_84390010[0]); i++) {
        ptr = &D_84390010[0]->unk_724->unk_01C[i];
        var_s5 += func_8430CDAC(ptr->unk_02, ptr->unk_26);
    }

    for (i = 0; i < func_84307EC4(D_84390010[1]); i++) {
        ptr = &D_84390010[1]->unk_724->unk_01C[i];
        var_s6 += func_8430CDAC(ptr->unk_02, ptr->unk_26);
    }

    if (var_s5 == var_s6) {
        return 3;
    }

    if (var_s6 < var_s5) {
        return 1;
    }

    if (var_s5 < var_s6) {
        return 2;
    }
}

s32 func_8430D02C(void) {
    s32 sp1C = 0;
    s32 var_v0;

    if (D_800AE540.unk_11ED == 0) {
        return 0;
    }

    if (func_8430CD0C() != 0) {
        switch (D_84390134) {
            case 1:
                func_843184E4(0xD);
                D_84390134 = 2;
                func_800367A0(0x3F, 0, 0);
                func_80041688();
                sp1C = 1;
                break;

            case 2:
                sp1C = 1;

                var_v0 = 0;
                if (D_84390120 >= 120.0f) {
                    var_v0 = 1;
                }

                D_84390120 += 1.0f;

                if (var_v0 != 0) {
                    D_84390240.unk_00->unk_40 = func_8430CE00();
                    func_8004B9C4(0x14);
                }
                break;
        }
    }
    return sp1C;
}

s32 func_8430D124(void) {
    if (D_800AE540.unk_11ED == 0) {
        return 0;
    }

    if (D_84390124 == 329.0f) {
        func_800367A0(0x3C, 0, 0);
    }

    if (D_84390124 == 91.0f) {
        func_800367A0(0x3D, 3, 0);
    }

    if (D_84390124 == 61.0f) {
        func_800367A0(0x3D, 2, 0);
    }

    if (D_84390124 == 31.0f) {
        func_800367A0(0x3D, 1, 0);
    }

    if (D_84390124 == 1.0f) {
        func_800367A0(0x3D, 0, 0);
    }

    if (D_84390124 == 0.0f) {
        return 1;
    }
    return 0;
}

void func_8430D268(void) {
    D_84390124 = D_800AE540.unk_11EF * 0x1E;
}

s32 func_8430D294(void) {
    if (D_84390124 > 0.0f) {
        D_84390124 -= 1.0f;
    }

    if (D_84390120 >= 150.0f) {
        return 1;
    }

    D_84390120 += 1.0f;
    return 0;
}

void func_8430D30C(void) {
    D_84390120 = 0.0f;
    func_8430D268();
}

s32 func_8430D334(unk_D_84390010* arg0) {
    unk_D_84390010_654* temp_v1 = &arg0->unk_654;

    if (arg0->unk_654.unk_10 == 3) {
        temp_v1->unk_1E += 0x38E;
        return 1;
    }
    return 0;
}

void func_8430D364(void) {
    unk_D_800FCB18* temp_a2;
    unk_D_800FCB18* temp_a3;
    unk_D_84390010_654* ptr1;
    unk_D_84390010_654* ptr2;
    unk_func_80026268_arg0* ptr3;
    unk_func_80026268_arg0* ptr4;

    ptr1 = &D_84390010[0]->unk_654;
    ptr2 = &D_84390010[1]->unk_654;
    temp_a2 = &D_84390010[0]->unk_654.unk_38;
    temp_a3 = &D_84390010[1]->unk_654.unk_38;

    ptr3 = &D_84390010[0]->unk_724->unk_01C[ptr1->unk_08];
    ptr4 = &D_84390010[1]->unk_724->unk_01C[ptr2->unk_08];

    if (D_84390288 != 0) {
        D_843900A8[0] = temp_a2->unk_0C = temp_a2->unk_28;
        D_843900A8[1] = temp_a3->unk_0C = temp_a3->unk_28;

        ptr3->unk_02 = temp_a2->unk_28;
        ptr4->unk_02 = temp_a3->unk_28;
    }
}

s32 func_8430D434(unk_D_84390010* arg0) {
    s32 i;
    s32 var_v1;
    unk_D_84390010_654* temp_v1;
    unk_D_800FCB18* temp_v0;

    temp_v1 = &arg0->unk_654;
    temp_v0 = &arg0->unk_654.unk_38;
    var_v1 = 0;

    if (arg0->unk_654.unk_38.unk_52 != 0) {
        for (i = 0; i < 4; i++) {
            if (((temp_v0->unk_52 >> 4) != i) && (temp_v0->unk_1F[i] != 0)) {
                var_v1 |= temp_v0->unk_32[i] & 0x3F;
            }
        }
    } else {
        for (i = 0; i < 4; i++) {
            if (temp_v0->unk_1F[i] != 0) {
                var_v1 |= temp_v0->unk_32[i] & 0x3F;
            }
        }
    }

    if (var_v1 == 0) {
        temp_v1->unk_1E = 0;
        temp_v1->unk_10 = 3;
        temp_v1->unk_14 = 4;
        return 1;
    }
    return 0;
}

s32 func_8430D574(unk_D_84390010* arg0, s32 arg1) {
    unk_D_800FCB18* ptr = &arg0->unk_654.unk_38;

    if (!(ptr->unk_32[arg1] & 0x3F)) {
        return 1;
    }

    if ((ptr->unk_52 & 0xF) && (arg1 == (ptr->unk_52 >> 4))) {
        return 1;
    }

    return 0;
}

void func_8430D5BC(unk_D_84390010* arg0) {
    s32 i;
    unk_D_84390010_654* temp_v0 = &arg0->unk_654;

    if (func_8430D434(arg0) == 0) {
        for (i = 0; i < 4; i++) {
            if (func_8430D574(arg0, i) == 0) {
                temp_v0->unk_04 = 1;
                temp_v0->unk_10 = 3;
                temp_v0->unk_14 = i;
                temp_v0->unk_0C = i;
                break;
            }
        }
    }
}

void func_8430D638(unk_D_84390010* arg0) {
    s32 i;
    unk_D_84390010_654* sp1C = &arg0->unk_654;

    for (i = 0; i < arg0->unk_720->unk_08[0]->unk_002; i++) {
        if ((arg0->unk_720->unk_08[0]->unk_01C[i].unk_02 != 0) && (i != sp1C->unk_08)) {
            func_8432B4B0();
            sp1C->unk_1C = 0;
            sp1C->unk_1E = 0;
            sp1C->unk_10 = 3;
            sp1C->unk_18 = i;
            return;
        }
    }

    func_8430D5BC(arg0);
}

void func_8430D6D0(unk_D_84390010* arg0) {
    unk_D_84390010_654* ptr = &arg0->unk_654;

    ptr->unk_2C = ptr->unk_2B;
    ptr->unk_C8 = &gControllers[arg0->unk_720->unk_08[ptr->unk_2C]->unk_001];
}

void func_8430D710(s32 arg0) {
    unk_D_84390010_654* sp2C;
    unk_D_84390010_654* sp28;
    UNUSED s32 pad;
    Controller* cont;

    sp2C = &D_84390010[arg0]->unk_654;
    sp28 = &D_84390010[arg0 == 0]->unk_654;
    cont = sp2C->unk_C8;

    if ((sp2C->unk_10 != 3) || !(cont->buttonPressed & 0x20)) {
        return;
    }

    if (sp2C->unk_2D == 0x10) {
        if (sp2C->unk_04 == 2) {
            func_8430D6D0(D_84390010[arg0]);
        }
        func_8432B4D0();
        sp2C->unk_10 = 2;
    }

    if (sp28->unk_2D != 0x10) {
        if (sp2C->unk_04 == 2) {
            func_8430D6D0(D_84390010[arg0]);
        }
        func_8432B4D0();
        sp2C->unk_10 = 0;
    }
}

void func_8430D814(void) {
    func_8430CC20();
    func_84370B7C(D_84390010[0]);
    func_84370B7C(D_84390010[1]);

    D_843900A8[0] = D_84390010[0]->unk_654.unk_38.unk_0C;
    D_843900A8[1] = D_84390010[1]->unk_654.unk_38.unk_0C;

    func_8436F9D8(0, 1);
    func_8436F9D8(1, 0);
}

s32 func_8430D8C4(unk_D_84390010* arg0) {
    unk_D_800FCB18* temp_v0 = &arg0->unk_654.unk_38;
    s32 i;
    s32 var_v1 = 0;

    if (temp_v0->unk_52 != 0) {
        for (i = 0; i < 4; i++) {
            if (((temp_v0->unk_52 >> 4) != i) && (temp_v0->unk_1F[i] != 0)) {
                var_v1 |= temp_v0->unk_32[i] & 0x3F;
            }
        }
    } else {
        for (i = 0; i < 4; i++) {
            if (temp_v0->unk_1F[i] != 0) {
                var_v1 |= temp_v0->unk_32[i] & 0x3F;
            }
        }
    }

    if (var_v1 == 0) {
        return 1;
    }
    return 0;
}

s32 func_8430D9EC(unk_D_84390010* arg0, unk_D_84390010* arg1) {
    UNUSED s32 pad[2];
    unk_D_84390010_654* sp1C = &arg0->unk_654;
    unk_D_84390010_654* temp_v0 = &arg1->unk_654;

    if ((arg0->unk_654.unk_2D == 0x10) && (arg1->unk_654.unk_2D == 0x10)) {
        if (sp1C->unk_10 == 3) {
            func_8430D334(arg0);
            return 1;
        }

        sp1C->unk_04 = 2;
        sp1C->unk_10 = 2;

        if (D_84390120 == 20.0f) {
            func_8432B4B0();
            D_84390138 = func_84383B5C(0);
            sp1C->unk_1C = 0;
            sp1C->unk_18 = D_84390138 - 4;
            sp1C->unk_1E = 0;
            sp1C->unk_10 = 3;
            sp1C->unk_04 = 2;
        }
        return 1;
    }

    if (sp1C->unk_2D == 0x10) {
        sp1C->unk_04 = 2;
        sp1C->unk_10 = 2;
        temp_v0->unk_10 = 3;
        temp_v0->unk_04 = 1;

        if (D_84390120 == 20.0f) {
            func_8432B4B0();
            D_84390138 = func_84383B5C(0);
            sp1C->unk_1C = 0;
            sp1C->unk_18 = D_84390138 - 4;
            sp1C->unk_1E = 0;
            sp1C->unk_10 = 3;
            sp1C->unk_04 = 2;
        }
        return 1;
    }

    return 0;
}

void func_8430DB58(unk_D_84390010* arg0, UNUSED unk_D_84390010* arg1) {
    unk_D_84390010_654* ptr = &arg0->unk_654;

    func_8430D334(arg0);
    ptr->unk_2A = 1;
    ptr->unk_04 = 1;
    ptr->unk_0C = ptr->unk_14;
    ptr->unk_10 = 3;
}

void func_8430DBA0(unk_D_84390010* arg0, unk_D_84390010* arg1) {
    unk_D_84390010_654* sp20 = &arg1->unk_654;
    unk_D_84390010_654* sp1C = &arg0->unk_654;

    func_8430D334(arg0);
    sp1C->unk_2A = 1;

    if ((D_84390120 == 30.0f) && (D_84390138 < 4)) {
        func_8432B4B0();
    }

    if ((D_84390138 < 4) && (D_84390120 >= 30.0f)) {
        sp1C->unk_10 = 1;
        sp1C->unk_04 = 1;
    }

    if (((D_84390120 >= 90.0f) || ((sp20->unk_10 == 3) && (D_84390120 >= 10.0f))) && (D_84390138 < 4)) {
        func_8432B4B0();
        sp1C->unk_04 = 1;
        sp1C->unk_10 = 3;
        sp1C->unk_0C = sp1C->unk_14;
    }
}

void func_8430DCD4(unk_D_84390010* arg0, unk_D_84390010* arg1) {
    unk_D_84390010_654* sp18;
    unk_D_84390010_654* sp14;
    s32 var_v0;

    sp18 = &arg0->unk_654;
    sp14 = &arg1->unk_654;

    if ((D_84390120 == 30.0f) && (D_84390138 < 4)) {
        func_8432B4B0();
    }

    if (D_84390138 < 4) {
        if (D_84390120 >= 30.0f) {
            sp18->unk_10 = 1;
            sp18->unk_04 = 1;
        }
    }

    if ((D_84390120 >= 90.0f) || ((sp14->unk_10 == 3) && (D_84390120 >= 10.0f))) {
        if (D_84390138 < 4) {
            func_8432B4B0();
            sp18->unk_04 = 1;
            sp18->unk_10 = 3;
            if (func_8430D8C4(arg0) != 0) {
                sp18->unk_14 = 4;
                sp18->unk_0C = 4;
            } else {
                var_v0 = D_84390138;
                sp18->unk_14 = var_v0;
                sp18->unk_0C = var_v0;
            }
        }
    }
}

s32 func_8430DE20(unk_D_84390010* arg0, unk_D_84390010* arg1) {
    unk_D_84390010_654* sp1C = &arg0->unk_654;
    unk_D_84390010_654* sp18 = &arg1->unk_654;

    if ((D_84390120 == 30.0f) && (D_84390138 >= 4)) {
        func_8432B4B0();
    }

    if (D_84390120 >= 30.0f) {
        if (D_84390138 >= 4) {
            sp1C->unk_10 = 2;
            sp1C->unk_04 = 2;
        }
    }

    if ((D_84390120 >= 90.0f) || ((sp18->unk_10 == 3) && (D_84390120 >= 10.0f))) {
        if (D_84390138 >= 4) {
            func_8432B4B0();
            sp1C->unk_1C = 0;
            sp1C->unk_18 = D_84390138 - 4;
            sp1C->unk_1E = 0;
            sp1C->unk_10 = 3;
            sp1C->unk_04 = 2;
        }
    }

    if (D_84390138 >= 4) {
        return 1;
    }
    return 0;
}

void func_8430DF60(UNUSED unk_D_800FCB18* arg0, UNUSED unk_D_800FCB18* arg1, UNUSED unk_D_84390010_654* arg2,
                   UNUSED unk_D_84390010_654* arg3, UNUSED unk_D_84390010* arg4) {
    if ((D_84390120 == 1.0f) && (D_8439013C == 0)) {
        D_8439013C = 1;
        D_84390138 = func_84383B5C(0);
    }
}

s32 func_8430DFCC(unk_D_84390010* arg0, unk_D_84390010* arg1) {
    unk_D_800FCB18* sp34 = &arg0->unk_654.unk_38;
    unk_D_800FCB18* sp30 = &arg1->unk_654.unk_38;
    unk_D_84390010_654* sp2C = &arg0->unk_654;
    unk_D_84390010_654* sp28 = &arg1->unk_654;

    if (func_8430D9EC(arg0, arg1) != 0) {
        return 0;
    }

    if (!(sp34->unk_4D & 0x60)) {
        sp34->unk_4C &= ~8;
        sp30->unk_4C &= ~8;

        if (!(sp34->unk_4C & 0x12)) {
            if (func_8430D334(arg0) != 0) {
                return 0;
            }

            if (D_84390120 == 0.0f) {
                D_8439013C = 0;
                return 0;
            }

            func_8430DF60(sp34, sp30, sp2C, sp28, arg1);

            if (func_8430DE20(arg0, arg1) != 0) {
                return 0;
            }

            if (!(sp34->unk_15 & 0x27)) {
                if (!(sp34->unk_4C & 0x21)) {
                    if (sp30->unk_4C & 0x20) {
                        func_8430DBA0(arg0, arg1);
                        sp34->unk_5A = 0xFF;
                    } else if (func_8430D334(arg0) != 0) {
                        return 0;
                    } else {
                        if (D_84390120 == 0.0f) {
                            D_8439013C = 0;
                            return 0;
                        }
                        func_8430DF60(sp34, sp30, sp2C, sp28, arg1);
                        func_8430DCD4(arg0, arg1);
                    }
                } else {
                    func_8430DBA0(arg0, arg1);
                }
            } else {
                func_8430DBA0(arg0, arg1);
            }
        } else {
            func_8430DB58(arg0, arg1);
        }
    } else {
        func_8430DB58(arg0, arg1);
    }

    return 0;
}

void func_8430E1CC(unk_D_84390010* arg0) {
    unk_D_84390010_654* sp18 = &arg0->unk_654;
    unk_D_84390010_654* temp_a0 = &D_84390010[func_84307F00(arg0) == 0]->unk_654;

    if (arg0->unk_720->unk_01 == 1) {
        D_84390148 = &gControllers[arg0->unk_720->unk_08[0]->unk_001];
        D_8439014C = &gControllers[arg0->unk_720->unk_08[0]->unk_001];
    } else {
        D_84390148 = &gControllers[arg0->unk_720->unk_08[0]->unk_001];
        D_8439014C = &gControllers[arg0->unk_720->unk_08[1]->unk_001];
    }

    if (temp_a0->unk_10 == 4) {
        sp18->unk_10 = 0;
        sp18->unk_04 = 0;
        return;
    }

    if (sp18->unk_10 != 4) {
        sp18->unk_2F = 0;
    }

    sp18->unk_10 = 4;

    if ((D_84390240.unk_00->unk_40 == 0) &&
        (BTN_IS_PRESSED(D_84390148, BTN_DLEFT) || BTN_IS_PRESSED(D_8439014C, BTN_DLEFT))) {
        sp18->unk_2F = 0;
        func_80048B90(1);
    }

    if ((D_84390240.unk_00->unk_40 == 0) &&
        (BTN_IS_PRESSED(D_84390148, BTN_DRIGHT) || BTN_IS_PRESSED(D_8439014C, BTN_DRIGHT))) {
        sp18->unk_2F = 1;
        func_80048B90(1);
    }

    if ((sp18->unk_2F == 1) && (BTN_IS_PRESSED(D_84390148, BTN_A) || BTN_IS_PRESSED(D_8439014C, BTN_A)) &&
        (D_84390240.unk_00->unk_40 == 0)) {
        func_80048B90(2);
        D_84390240.unk_00->unk_40 = (func_84307F00(arg0) == 0) + 1;
        func_8004B9C4(0x14);
    } else if ((sp18->unk_2F == 0) && (BTN_IS_PRESSED(D_84390148, BTN_A) || BTN_IS_PRESSED(D_8439014C, BTN_A))) {
        sp18->unk_10 = 0;
        sp18->unk_04 = 0;
        func_80048B90(3);
    }
}

void func_8430E490(unk_D_84390010* arg0) {
    unk_D_84390010_654* temp_v0 = &arg0->unk_654;
    unk_D_800FCB18* temp_v1 = &D_84390010[func_84307F00(arg0) == 0]->unk_654.unk_38;

    if (temp_v1->unk_4C & 0x20) {
        arg0->unk_654.unk_38.unk_5A = 0xFF;
    }

    if (temp_v0->unk_2D != 0x10) {
        temp_v0->unk_2D = 0xF;
    }

    temp_v0->unk_1C = 0;
    func_843193F4(arg0);
}

s32 func_8430E504(unk_D_84390010* arg0) {
    if (arg0->unk_720->unk_08[arg0->unk_654.unk_2C]->unk_01C[arg0->unk_654.unk_18].unk_02 != 0) {
        return 1;
    }

    func_843193F4(arg0);
    func_84319408(arg0, 3);
    func_8432B4F0();
    return 0;
}

void func_8430E580(unk_D_84390010* arg0) {
    func_843193F4(arg0);
    func_84319408(arg0, 4);
}

void func_8430E5AC(unk_D_84390010* arg0, s32 arg1) {
    if (arg1 == 1) {
        D_84390148 = &gControllers[arg0->unk_720->unk_08[0]->unk_001];
        D_8439014C = &gControllers[arg0->unk_720->unk_08[0]->unk_001];
    } else {
        D_84390148 = &gControllers[arg0->unk_720->unk_08[0]->unk_001];
        D_8439014C = &gControllers[arg0->unk_720->unk_08[1]->unk_001];
    }

    if (arg1 == 1) {
        if (BTN_IS_PRESSED(D_84390148, BTN_A | BTN_B | BTN_CUP | BTN_CDOWN | BTN_CLEFT | BTN_CRIGHT)) {
            arg0->unk_654.unk_2C = 0;
            func_843089FC(arg0, D_84390148);
        } else if (BTN_IS_PRESSED(D_8439014C, BTN_A | BTN_B | BTN_CUP | BTN_CDOWN | BTN_CLEFT | BTN_CRIGHT)) {
            func_843089FC(arg0, D_8439014C);
            arg0->unk_654.unk_2C = 0;
        }
    } else if (BTN_IS_PRESSED(D_84390148, BTN_A | BTN_B | BTN_CUP | BTN_CDOWN | BTN_CLEFT | BTN_CRIGHT)) {
        func_843089FC(arg0, D_84390148);
        arg0->unk_654.unk_2C = 0;
    } else if (BTN_IS_PRESSED(D_8439014C, BTN_A | BTN_B | BTN_CUP | BTN_CDOWN | BTN_CLEFT | BTN_CRIGHT)) {
        func_843089FC(arg0, D_8439014C);
        arg0->unk_654.unk_2C = 1;
    }
}

void func_8430E72C(unk_D_84390010* arg0, Controller* arg1) {
    unk_D_84390010_654* sp1C;
    unk_D_800AE540_0004* temp_a1;

    sp1C = &arg0->unk_654;

    func_8430E5AC(arg0, arg0->unk_720->unk_01);
    temp_a1 = arg0->unk_720->unk_08[sp1C->unk_2C];
    arg1 = sp1C->unk_C8;

    if (temp_a1->unk_002 < 4) {
        if (BTN_IS_PRESSED(arg1, BTN_CUP)) {
            sp1C->unk_18 = 0;
        } else if (BTN_IS_PRESSED(arg1, BTN_CRIGHT)) {
            sp1C->unk_18 = 1;
        } else if (BTN_IS_PRESSED(arg1, BTN_CDOWN)) {
            sp1C->unk_18 = 2;
        } else {
            return;
        }
    } else {
        if (BTN_IS_PRESSED(arg1, BTN_CUP)) {
            sp1C->unk_18 = 0;
        }

        if (BTN_IS_PRESSED(arg1, BTN_CLEFT)) {
            sp1C->unk_18 = 1;
        }

        if (BTN_IS_PRESSED(arg1, BTN_B)) {
            sp1C->unk_18 = 2;
        }

        if (BTN_IS_PRESSED(arg1, BTN_CRIGHT)) {
            sp1C->unk_18 = 3;
        }

        if (BTN_IS_PRESSED(arg1, BTN_CDOWN)) {
            sp1C->unk_18 = 4;
        }

        if (BTN_IS_PRESSED(arg1, BTN_A)) {
            sp1C->unk_18 = 5;
        }
    }

    if (BTN_IS_PRESSED(arg1, BTN_A | BTN_B | BTN_CUP | BTN_CDOWN | BTN_CLEFT | BTN_CRIGHT)) {
        if ((sp1C->unk_08 == sp1C->unk_18) && (sp1C->unk_2C == sp1C->unk_2B)) {
            if (func_8430E504(arg0) != 0) {
                func_8432B4F0();
                func_8430E580(arg0);
            }
        } else if (((temp_a1->unk_002 - 1) >= sp1C->unk_18) && (func_8430E504(arg0) != 0)) {
            func_8432B4B0();
            sp1C->unk_1C = 0;
            sp1C->unk_1E = 0;
            sp1C->unk_10 = 3;
        }
    }
}

void func_8430E8E8(unk_D_84390010* arg0) {
    UNUSED s32 pad;
    s32 idx;
    unk_D_84390010_654* sp18 = &arg0->unk_654;

    if (arg0->unk_720->unk_01 == 1) {
        D_84390148 = &gControllers[arg0->unk_720->unk_08[0]->unk_001];
        D_8439014C = &gControllers[arg0->unk_720->unk_08[0]->unk_001];
    } else {

        D_84390148 = &gControllers[arg0->unk_720->unk_08[sp18->unk_2C]->unk_001];
        idx = sp18->unk_2C == 0;
        D_8439014C = &gControllers[arg0->unk_720->unk_08[idx]->unk_001];
    }

    if (arg0->unk_8C4.unk_00 != 0) {
        if (sp18->unk_C8->buttonPressed & 0xE03F) {
            func_843193F4(arg0);
        }
    } else if (sp18->unk_10 == 0) {
        sp18->unk_10 = 2;
    } else if (((D_84390148->buttonPressed & 0x20) || (D_8439014C->buttonPressed & 0x20)) && (sp18->unk_2D != 0x10) &&
               !(D_84390148->buttonDown & 0x10) && !(D_8439014C->buttonDown & 0x10)) {
        func_8430D6D0(arg0);
        func_8432B4D0();
        sp18->unk_10 = 0;
    } else {
        sp18->unk_1C = 0;
        if ((D_84390148->buttonDown & 0x10) || (D_8439014C->buttonDown & 0x10)) {
            if ((D_84390148->buttonPressed & 0x10) || (D_8439014C->buttonPressed & 0x10)) {
                func_8432B490();
            }
            sp18->unk_1C = 1;
        }
        func_8430E72C(arg0, sp18->unk_C8);
    }
}

void func_8430EB1C(unk_D_84390010* arg0) {
    unk_D_84390010_654* temp_v0 = &arg0->unk_654;
    unk_D_800FCB18* temp_v1 = &arg0->unk_654.unk_38;

    if (arg0->unk_654.unk_14 != 4) {
        temp_v0->unk_0C = temp_v0->unk_14;
        if (temp_v0->unk_2A == 0) {
            temp_v1->unk_5A = temp_v1->unk_1F[temp_v0->unk_0C];
        }
    } else {
        if (temp_v1->unk_4C & 0x20) {
            temp_v0->unk_0C = temp_v0->unk_14;
        } else {
            temp_v0->unk_14 = 0;
            temp_v0->unk_0C = 0;
            temp_v1->unk_5A = 0xA5;
        }
    }

    temp_v0->unk_1C = 0;
    func_843193F4(arg0);
}

s32 func_8430EBA8(unk_D_84390010* arg0) {
    s32 i;
    s32 temp_a1;
    s32 var_v1;
    unk_D_84390010_654* temp_v0;
    unk_D_800FCB18* temp_a0;
    Controller* cont;

    temp_v0 = &arg0->unk_654;
    temp_a0 = &arg0->unk_654.unk_38;
    cont = arg0->unk_654.unk_C8;
    var_v1 = 0;

    if (temp_a0->unk_52 != 0) {
        temp_a1 = temp_a0->unk_52 >> 4;
        for (i = 0; i < 4; i++) {
            if ((temp_a1 != i) && (temp_a0->unk_1F[i] != 0)) {
                var_v1 |= temp_a0->unk_32[i] & 0x3F;
            }
        }
    } else {
        for (i = 0; i < 4; i++) {
            if (temp_a0->unk_1F[i] != 0) {
                var_v1 |= temp_a0->unk_32[i] & 0x3F;
            }
        }
    }

    if (var_v1 == 0) {
        if (arg0->unk_8C4.unk_00 == 0) {
            if (temp_v0->unk_10 == 0) {
                temp_v0->unk_10 = 1;
            }
            func_843193F4(arg0);
            func_84319408(arg0, 0);
        } else if (cont->buttonPressed & 0x20) {
            func_843193F4(arg0);
            temp_v0->unk_10 = 0;
            func_8432B4D0();
        } else if (cont->buttonPressed & 0x8000) {
            func_843193F4(arg0);
            temp_v0->unk_1E = 0;
            temp_v0->unk_10 = 3;
            temp_v0->unk_14 = 4;
        }
        return 1;
    }
    return 0;
}

s32 func_8430ED88(unk_D_84390010* arg0) {
    UNUSED s32 pad[2];
    unk_D_84390010_654* sp24 = &arg0->unk_654;
    unk_D_800FCB18* ptr = &arg0->unk_654.unk_38;

    if (!(ptr->unk_32[sp24->unk_14] & 0x3F)) {
        func_8432B4F0();
        func_843193F4(arg0);
        func_84319408(arg0, 1);
        return 1;
    }

    if ((ptr->unk_52 & 0xF) && (sp24->unk_14 == (ptr->unk_52 >> 4))) {
        func_8432B4F0();
        func_843193F4(arg0);
        func_84319408(arg0, 2);
        return 1;
    }

    func_8432B4B0();
    sp24->unk_1E = 0;
    sp24->unk_10 = 3;
    sp24->unk_1C = 0;
    return 0;
}

void func_8430EE50(unk_D_84390010* arg0) {
    Controller* cont = arg0->unk_654.unk_C8;

    if ((cont->buttonPressed & 8) != 0) {
        if ((arg0->unk_654.unk_38.unk_1F[0] != 0) && (arg0->unk_654.unk_38.unk_1F[0] < 0xA6)) {
            arg0->unk_654.unk_14 = 0;
            func_8430ED88(arg0);
            return;
        }
    }

    if ((cont->buttonPressed & 1) != 0) {
        if ((arg0->unk_654.unk_38.unk_1F[1] != 0) && (arg0->unk_654.unk_38.unk_1F[1] < 0xA6)) {
            arg0->unk_654.unk_14 = 1;
            func_8430ED88(arg0);
            return;
        }
    }

    if ((cont->buttonPressed & 4) != 0) {
        if ((arg0->unk_654.unk_38.unk_1F[2] != 0) && (arg0->unk_654.unk_38.unk_1F[2] < 0xA6)) {
            arg0->unk_654.unk_14 = 2;
            func_8430ED88(arg0);
            return;
        }
    }

    if ((cont->buttonPressed & 2) != 0) {
        if ((arg0->unk_654.unk_38.unk_1F[3] != 0) && (arg0->unk_654.unk_38.unk_1F[3] < 0xA6)) {
            arg0->unk_654.unk_14 = 3;
            func_8430ED88(arg0);
            return;
        }
    }

    if ((cont->buttonPressed & 8) || (cont->buttonPressed & 1) || (cont->buttonPressed & 4) ||
        (cont->buttonPressed & 2)) {
        func_8432B4F0();
    }
}

// PORT: latido de la batalla para la pantalla de abajo del 3DS (sube en cada paso del jugador 1 mientras hay batalla)
u32 gPsBatTick;
u32 gPsBatOn; /* 1 mientras corre la batalla (lo pone y lo quita func_84301A2C) */
u32 gPsAtkStart[2]; /* cuantas veces arranco un movimiento cada lado (fragment62_2EC3C0.c) */
u32 gPsHpBar[3]; /* barra de vida con mas vida que la maxima: veces, vida, maxima (fragment62_2FA4D0.c) */
extern u32 gPsBatMenuShow; /* en 6A40.c */
// PORT (banco de pruebas, ataques.txt): movimiento de la lista que le toca a cada lado y si ya lo uso
s32 gPsAtkActual[2];
s32 gPsAtkUsado[2];

void func_8430EF4C(unk_D_84390010* arg0) {
    UNUSED s32 pad[2];
    Controller* sp1C = arg0->unk_654.unk_C8;
    unk_D_84390010_654* temp_v0 = &arg0->unk_654;

    if (arg0 == D_84390010[0]) {
        gPsBatTick++;
    }
#ifdef PORT
    else if (arg0 == D_84390010[1]) {
        extern u32 gPsBatTick2; /* el lado del jugador 2: para el tablero de un 3DS invitado */
        gPsBatTick2++;
    }
#endif
    // PORT (banco de pruebas, no cambia el juego normal): con sdmc:/3ds/pokestadium/ataques.txt = N los dos
    // lados recorren la lista de movimientos (N, N+1, ... hasta 0xA5): cada vez que el jugador 1 llega a su menu,
    // al que ya uso el suyo (gPsAtkUsado, lo marca fragment62_2EC3C0.c al arrancar la animacion) le toca el
    // siguiente; el jugador 1 lo lleva en C arriba y el rival en sus cuatro. A los dos se les quita el estado, la
    // furia, las drenadoras y el movimiento anulado, y ningun golpe debilita (fragment62_359F90.c), para que la
    // pelea no se acabe ni se atore. Los que debilitan de un golpe y Explosion van al final, solo el jugador 1.
    {
        extern s32 ps_flag(const char* name, s32 dflt);
        extern void ps_printf(const char* fmt, ...);
        static const u8 sPsLast[] = { 0x0C, 0x20, 0x5A, 0x99 };
        static s32 sPsAtk = -2;
        static s32 sPsArmed = 1;
        static s32 sPsTries[2];
        if (sPsAtk == -2) {
            sPsAtk = ps_flag("ataques", -1);
        }
        {   /* (solo para ubicar los datos de la batalla en el emulador: batalladump.txt) */
            static s32 sDump = -1, sWas;
            if (sDump < 0) sDump = ps_flag("batalladump", 0) == 1;
            if (sDump && (arg0 == D_84390010[0])) {
                if (temp_v0->unk_04 == 1 && !sWas) {
                    s32 k, i, j;
                    for (k = 0; k < 2; k++) {
                        const u8* m = (const u8*)&D_84390010[k]->unk_654.unk_38;
                        ps_printf("[bat] lado %d activo:", (int)k);
                        for (i = 0; i < 0x64; i++) ps_printf(" %02x", m[i]);
                        ps_printf("\n[bat] lado %d 654:", (int)k);
                        for (i = 0; i < 0x38; i++) ps_printf(" %02x", ((const u8*)&D_84390010[k]->unk_654)[i]);
                        ps_printf("\n");
                        {
                            unk_D_800AE540_0004* t = D_84390010[k]->unk_720->unk_08[0];
                            ps_printf("[bat] lado %d equipo: unk_01 %d, de %d (campos 0..2: %d %d %d)\n", (int)k, (int)D_84390010[k]->unk_720->unk_01, (int)t->unk_002, (int)t->unk_000, (int)t->unk_001, (int)t->unk_002);
                            for (j = 0; j < 6; j++) {
                                ps_printf("[bat] lado %d equipo %d:", (int)k, (int)j);
                                for (i = 0; i < 0x54; i++) ps_printf(" %02x", ((const u8*)&t->unk_01C[j])[i]);
                                ps_printf("\n");
                            }
                        }
                    }
                }
                sWas = temp_v0->unk_04 == 1;
            }
        }
        if ((sPsAtk > 0) && (arg0 == D_84390010[0])) {
            if (temp_v0->unk_04 != 1) {
                sPsArmed = 1;
            } else if (sPsArmed) {
                s32 k;
                s32 n;
                sPsArmed = 0;
                for (k = 0; k < 2; k++) {
                    unk_D_800FCB18* mon = &D_84390010[k]->unk_654.unk_38;
                    // tres intentos por movimiento: algunos fallan sin animacion (Dream Eater sin dormir)
                    if ((gPsAtkActual[k] != 0) && !gPsAtkUsado[k] && (++sPsTries[k] < 3)) {
                        // el mismo otra vez
                    } else {
                        while ((sPsAtk == 0x0C) || (sPsAtk == 0x20) || (sPsAtk == 0x5A) || (sPsAtk == 0x78) ||
                               (sPsAtk == 0x99)) {
                            sPsAtk++;
                        }
                        if (sPsAtk <= 0xA5) {
                            gPsAtkActual[k] = sPsAtk++;
                        } else if ((k == 0) && (sPsAtk < 0xA6 + (s32)sizeof(sPsLast))) {
                            gPsAtkActual[k] = sPsLast[sPsAtk - 0xA6];
                            sPsAtk++;
                        } else {
                            gPsAtkActual[k] = 0x96; // Splash
                        }
                        gPsAtkUsado[k] = 0;
                        sPsTries[k] = 0;
                    }
                    for (n = (k == 0) ? 0 : 3; n >= 0; n--) {
                        mon->unk_1F[n] = gPsAtkActual[k];
                        mon->unk_32[n] = 0x3F;
                    }
                    mon->unk_15 = 0;
                    mon->unk_4D &= ~0xC0; // furia y drenadoras
                    mon->unk_52 = 0;
                }
                ps_printf("[ataque] %d %d\n", (int)gPsAtkActual[0], (int)gPsAtkActual[1]);
            }
        }
    }

    if ((temp_v0->unk_04 == 1) && (func_8430EBA8(arg0) == 0)) {
        if (arg0->unk_8C4.unk_00 != 0) {
            if (BTN_IS_PRESSED(sp1C,
                               BTN_A | BTN_B | BTN_Z | BTN_L | BTN_R | BTN_CUP | BTN_CDOWN | BTN_CLEFT | BTN_CRIGHT)) {
                func_843193F4(arg0);
            }
        } else {
            if (temp_v0->unk_10 == 0) {
                temp_v0->unk_10 = 1;
            } else if (BTN_IS_PRESSED(sp1C, BTN_L) && !BTN_IS_DOWN(sp1C, BTN_R)) {
                temp_v0->unk_10 = 0;
                func_8432B4D0();
            } else {
                temp_v0->unk_1C = 0;
                if (BTN_IS_DOWN(sp1C, BTN_R)) {
                    temp_v0->unk_1C = 1;
                }

                if (BTN_IS_PRESSED(sp1C, BTN_R)) {
                    func_8432B490();
                }

                func_8430EE50(arg0);
            }
        }
    }
}

s32 func_8430F044(unk_D_84390010* arg0, UNUSED Controller* arg1) {
    arg0->unk_654.unk_2A = 1;
    func_8430EF4C(arg0);
    arg0->unk_654.unk_2A = 1;
    return 0;
}

void func_8430F080(unk_D_84390010* arg0) {
    unk_D_84390010_654* ptr = &arg0->unk_654;

    func_8430D334(arg0);
    ptr->unk_2A = 1;
    ptr->unk_10 = 3;
    ptr->unk_0C = ptr->unk_14;
}

void func_8430F0C0(unk_D_84390010* arg0) {
    unk_D_84390010_654* temp_v1 = &arg0->unk_654;
    unk_D_84390010_654* temp_t0 = &D_84390010[func_84307F00(arg0) == 0]->unk_654;

    if (temp_v1->unk_10 == 0) {
        if (arg0->unk_720->unk_01 == 1) {
            D_84390148 = &gControllers[arg0->unk_720->unk_08[0]->unk_001];
            D_8439014C = &gControllers[arg0->unk_720->unk_08[0]->unk_001];
        } else {
            D_84390148 = &gControllers[arg0->unk_720->unk_08[0]->unk_001];
            D_8439014C = &gControllers[arg0->unk_720->unk_08[1]->unk_001];
        }

        if (temp_v1->unk_C8->buttonPressed & 0x8000) {
            temp_v1->unk_04 = 1;
        } else if ((D_84390148->buttonPressed | D_8439014C->buttonPressed) & 0x4000) {
            temp_v1->unk_04 = 2;
        } else if ((D_84390148->buttonPressed | D_8439014C->buttonPressed) & 0x1000) {
            temp_v1->unk_04 = 3;
        } else {
            temp_v1->unk_04 = 0;
        }

        if ((temp_v1->unk_C8->buttonPressed & 0x8000) ||
            (((D_84390148->buttonPressed | D_8439014C->buttonPressed) & 0x4000) != 0) ||
            (((D_84390148->buttonPressed | D_8439014C->buttonPressed) & 0x1000) && (temp_t0->unk_10 != 4))) {
            func_8432B4B0();
        }
    }
}

s32 func_8430F27C(unk_D_84390010* arg0) {
    func_84307F00(arg0);

    if (func_8430D334(arg0) != 0) {
        return 1;
    }

    if (func_8430D124() != 0) {
        if (arg0->unk_654.unk_04 == 2) {
            func_8430D638(arg0);
        } else {
            func_8430D5BC(arg0);
        }
        return 1;
    }

    func_8430F0C0(arg0);

    switch (arg0->unk_654.unk_04) {
        case 2:
            func_8430E8E8(arg0);
            return 1;

        case 3:
            func_8430E1CC(arg0);
            return 1;

        case 1:
            break;
    }
    return 0;
}

s32 func_8430F350(unk_D_84390010* arg0, unk_D_84390010* arg1) {
    unk_D_84390010_654* sp1C = &arg0->unk_654;
    unk_D_84390010_654* temp_v0 = &arg1->unk_654;

    if ((sp1C->unk_2D == 0x10) && (temp_v0->unk_2D == 0x10)) {
        if (sp1C->unk_10 == 3) {
            func_8430D334(arg0);
            return 1;
        }

        if (func_8430D124() != 0) {
            func_8430D638(arg0);
            return 1;
        }

        sp1C->unk_04 = 2;
        sp1C->unk_10 = 2;
        func_8430E8E8(arg0);
        return 1;
    }

    if (sp1C->unk_2D == 0x10) {
        if (func_8430D124() != 0) {
            func_8430D638(arg0);
            return 1;
        }
        sp1C->unk_04 = 2;
        temp_v0->unk_04 = 1;
        sp1C->unk_10 = 2;
        temp_v0->unk_10 = 3;
        func_8430E8E8(arg0);
        return 1;
    }
    return 0;
}

void func_8430F458(void) {
    D_84390010[0]->unk_728.unk_168->unk_00.unk_01 |= 1;
    D_84390010[0]->unk_728.unk_000.unk_000.unk_01 |= 1;
    D_84390010[1]->unk_728.unk_168->unk_00.unk_01 |= 1;
    D_84390010[1]->unk_728.unk_000.unk_000.unk_01 |= 1;
}

void func_8430F4AC(void) {
    D_84390010[0]->unk_728.unk_168->unk_00.unk_01 &= ~1;
    D_84390010[0]->unk_728.unk_000.unk_000.unk_01 &= ~1;
    D_84390010[1]->unk_728.unk_168->unk_00.unk_01 &= ~1;
    D_84390010[1]->unk_728.unk_000.unk_000.unk_01 &= ~1;
}

void func_8430F500(void) {
    static u16 D_84385758[][3] = {
        { 0x17C, 0, 0 },        { 0xA, BTN_L, 0 },  { 0xA, BTN_R, 0 }, { 0xC8, BTN_START, 0 },
        { 0xC8, BTN_START, 0 }, { 0xDC, BTN_A, 0 }, { 0, 0, 0 },
    };
    Controller* controller = &D_84390150;

    controller->buttonPressed = 0;

    if (D_84390178.unk_00 == 0) {
        D_84390178.unk_00 = D_84385758[D_84390174][0];
        if (D_84390178.unk_00 != 0) {
            controller->buttonPressed = D_84385758[D_84390174][1];
            controller->buttonDown = D_84385758[D_84390174][2];
            D_84390174++;
        }
    }

    if (D_84390178.unk_00 > 0) {
        D_84390178.unk_00--;
    }
}

void func_8430F598(unk_D_84390010* arg0, unk_D_84390010* arg1) {
    unk_D_800FCB18* temp_v0 = &arg0->unk_654.unk_38;
    unk_D_800FCB18* temp_v1 = &arg1->unk_654.unk_38;

    if (!(arg0->unk_654.unk_38.unk_4D & 0x60)) {
        temp_v0->unk_4C &= ~8;
        temp_v1->unk_4C &= ~8;
        if (temp_v0->unk_4C & 0x12) {
            arg0->unk_654.unk_2A = 1;
        }
    } else {
        arg0->unk_654.unk_2A = 1;
    }
}

void func_8430F5F4(void) {
    unk_D_84390010_654* sp24 = &D_84390010[0]->unk_654;
    unk_D_84390010_654* sp20 = &D_84390010[1]->unk_654;
    unk_D_800FCB18* sp1C = &D_84390010[0]->unk_654.unk_38;
    unk_D_800FCB18* sp18 = &D_84390010[1]->unk_654.unk_38;
    Controller* cont = &D_84390150;

    func_8430F500();
    func_8430F598(D_84390010[0], D_84390010[1]);
    func_8430F598(D_84390010[1], D_84390010[0]);

    if (cont->buttonPressed & 0x20) {
        func_8430F458();
        func_843074A0(D_84390010[0]);
        func_843074A0(D_84390010[1]);
    }

    if (cont->buttonPressed & 0x10) {
        func_8430F4AC();
    }

    if (cont->buttonPressed & 0x1000) {
        sp24->unk_04 = 0;
        sp20->unk_04 = 0;

        if (sp24->unk_2A == 0) {
            sp1C->unk_5A = func_843841C4(0, 0);
        }

        if (sp20->unk_2A == 0) {
            sp18->unk_5A = func_843841C4(1, 0);
        }

        sp24->unk_10 = 3;
        sp20->unk_10 = 3;

        if ((sp24->unk_10 == 3) && (sp20->unk_10 == 3)) {
            func_84320108();
        }
    }

    func_8430D364();

    if (cont->buttonPressed & 0x2000) {
        D_84390174 = 0;
        D_84390178.unk_00 = 0;
    }

    if (cont->buttonPressed & 0x8000) {
        D_84390240.unk_00->unk_40 = 3;
    }
}

void func_8430F794(unk_D_84390010* arg0, unk_D_84390010* arg1) {
    UNUSED s32 pad;
    unk_D_800FCB18* sp20 = &arg0->unk_654.unk_38;
    unk_D_800FCB18* sp1C = &arg1->unk_654.unk_38;

    // PORT (banco de pruebas): con ataques.txt la furia no dura (el que la usa ya no vuelve a abrir su menu)
    {
        extern s32 ps_flag(const char* name, s32 dflt);
        static s32 sPsOn = -2;
        if (sPsOn == -2) {
            sPsOn = ps_flag("ataques", -1);
        }
        if (sPsOn > 0) {
            sp20->unk_4D &= ~0x40;
        }
    }

    if (func_8430F350(arg0, arg1) == 0) {
        if (!(sp20->unk_4D & 0x60)) {
            sp20->unk_4C &= ~8;
            sp1C->unk_4C &= ~8;
            if (!(sp20->unk_4C & 0x12)) {
                if (func_8430F27C(arg0) == 0) {
                    if (!(sp20->unk_15 & 0x27)) {
                        if (!(sp20->unk_4C & 0x21)) {
                            if (sp1C->unk_4C & 0x20) {
                                func_8430F044(arg0, arg0->unk_654.unk_C8);
                                sp20->unk_5A = 0xFF;
                            } else {
                                func_8430EF4C(arg0);
                            }
                        } else {
                            func_8430F044(arg0, arg0->unk_654.unk_C8);
                        }
                    } else {
                        func_8430F044(arg0, arg0->unk_654.unk_C8);
                    }
                }
            } else {
                func_8430F080(arg0);
            }
        } else {
            func_8430F080(arg0);
        }
    }
}

void func_8430F8B8(void) {
    unk_D_84390010_654* sp24 = &D_84390010[0]->unk_654;
    unk_D_84390010_654* sp20 = &D_84390010[1]->unk_654;
    unk_D_800FCB18* sp1C = &D_84390010[0]->unk_654.unk_38;
    unk_D_800FCB18* sp18 = &D_84390010[1]->unk_654.unk_38;

#ifdef PORT
    /* batalla por Link (port/ps_linkbat.c): esto corre en cada cuadro mientras se esperan las ordenes. Se graban (o
     * se meten, en el 3DS que sigue) los botones de cada lado humano con el cuadro en que entraron, y al empezar
     * cada turno una suma de los dos lados */
    {
        extern s32 gPsLbMode;
        extern s32 ps_lb_menu(s32 side, s32 inMenu, u16* pressed, u16* down);
        extern u32 ps_lb_hash(const void* p, u32 n, u32 h);
        extern void ps_lb_turn(u32 hash);
        s32 k;
        for (k = 0; gPsLbMode && (k < 2); k++) {
            Controller* c = D_84390010[k]->unk_654.unk_C8;
            const s32 human = !(D_84390010[k]->unk_724->unk_000 & 2) && (c != NULL);
            u16 dummyP = 0, dummyD = 0;
            if (ps_lb_menu(k, human && (D_84390010[k]->unk_654.unk_10 != 3), human ? &c->buttonPressed : &dummyP,
                           human ? &c->buttonDown : &dummyD) && (k == 0)) {
                u32 h = 2166136261u;
                s32 j;
                for (j = 0; j < 2; j++) {
                    unk_D_800AE540_0004* t = D_84390010[j]->unk_720->unk_08[0];
                    h = ps_lb_hash(&D_84390010[j]->unk_654.unk_38, 0x64, h);
                    h = ps_lb_hash(t->unk_01C, sizeof(t->unk_01C), h);
                }
                ps_lb_turn(h);
            }
        }
    }
#endif

    if (D_84390010[0]->unk_724->unk_000 & 2) {
        D_84390144 = D_843C4DC4;
        func_8430DFCC(D_84390010[0], D_84390010[1]);
        D_843C4DC4 = D_84390144;
    } else {
        func_8430F794(D_84390010[0], D_84390010[1]);
    }

    if (D_84390010[1]->unk_724->unk_000 & 2) {
        D_84390144 = D_843C4DC4;
        func_8430DFCC(D_84390010[1], D_84390010[0]);
        D_843C4DC4 = D_84390144;
    } else {
        func_8430F794(D_84390010[1], D_84390010[0]);
    }

    if ((sp24->unk_10 == 3) && (sp20->unk_10 == 3)) {
#ifdef PORT
        { extern void ps_lb_cmd_done(void); ps_lb_cmd_done(); } /* las ordenes de los dos lados ya estan */
#endif
        if (func_8430CD0C() != 0) {
            D_84390134 = 1;
        }

        if (sp24->unk_04 == 2) {
            func_8430E490(D_84390010[0]);
        } else {
            func_8430EB1C(D_84390010[0]);
        }

        if (sp20->unk_04 == 2) {
            func_8430E490(D_84390010[1]);
        } else {
            func_8430EB1C(D_84390010[1]);
        }

        if ((sp24->unk_04 == 2) || (sp20->unk_04 == 2)) {
            func_843202A0();
        } else {
            func_84320108();
        }
    } else {
        if (!(D_84390010[0]->unk_724->unk_000 & 2) && !(sp1C->unk_4D & 0x60) && !(sp1C->unk_4C & 0x12)) {
            func_8430D710(0);
        }

        if (!(D_84390010[1]->unk_724->unk_000 & 2) && !(sp18->unk_4D & 0x60) && !(sp18->unk_4C & 0x12)) {
            func_8430D710(1);
        }
    }
}

void func_8430FB20(void) {
    D_84390288 = 0;
    if (D_800AE540.unk_0000 == 0x10) {
        func_8430F5F4();
    } else {
        func_8430F8B8();
    }
}

void func_8430FB68(void) {
    unk_D_84390010_654* sp1C = &D_84390010[0]->unk_654;
    unk_D_84390010_654* sp18 = &D_84390010[1]->unk_654;

    if (func_8430D02C() == 0) {
        D_84390010[0]->unk_4C8 = 0;
        D_84390010[1]->unk_4C8 = 0;

        if (sp1C->unk_2A != 1) {
            sp1C->unk_2A = 0;
        }

        if (sp18->unk_2A != 1) {
            sp18->unk_2A = 0;
        }

        func_8430FB20();
        func_8430CCC8();
        func_8430D294();
    }
}
