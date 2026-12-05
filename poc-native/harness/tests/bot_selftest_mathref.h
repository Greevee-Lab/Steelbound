/* bot_selftest_mathref.h - W661 BOT-AI: fest eingetragene Referenzbits der bot_math-Funktionen (Szenario 8).
 * fn: 0 sin, 1 cos, 2 atan2(y, x), 3 exp, 4 asin, 5 wrap, 6 atan. Erstbelegung W661 (MSVC x86/SSE2, /fp:precise). */
static const math_ref MATH_REF[] = {
    { 0, 0.5, 0, 0x3FDEAEE8744B05F0ull },
    { 0, -2.75, 0, 0xBFD86D2239C183FBull },
    { 0, 100.125, 0, 0xBFD946216F45105Cull },
    { 1, 0.5, 0, 0x3FEC1528065B7D50ull },
    { 1, 3, 0, 0xBFEFAE04BE85E5D2ull },
    { 1, -7.5, 0, 0x3FD62F45E66F5C2Full },
    { 2, 1, 1, 0x3FE921FB54442D18ull },
    { 2, -3, 0.25, 0x400877B56104E566ull },
    { 2, -0.5, -2, 0xBFFD0D6A1369BD34ull },
    { 2, 4, -0.001, 0xBF30624DCD37A608ull },
    { 3, 1, 0, 0x4005BF0A8B14576Aull },
    { 3, -3.25, 0, 0x3FA3DA368521902Dull },
    { 3, 10.5, 0, 0x40E1BB7015E84D3Bull },
    { 4, 0.29999999999999999, 0, 0x3FD380159E14F6FEull },
    { 4, -0.94999999999999996, 0, 0xBFF40D41159F340Aull },
    { 5, 7, 0, 0x3FE6F0255DDE9740ull },
    { 5, -10, 0, 0x400487ED5110B460ull },
    { 6, 0.20000000000000001, 0, 0x3FC94441F8F7260Cull },
    { 6, 5, 0, 0x3FF5F97315254856ull },
};
