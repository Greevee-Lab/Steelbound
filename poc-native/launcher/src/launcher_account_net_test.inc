/* launcher_account_net_test.inc - Selbsttest Konto-Netzteil (lacc_selftest) mit Loopback-Attrappen.
 * W939 V9: mechanisch aus launcher_account_net.c verschoben (Reihenfolge und Wortlaut gleich); nur im
 * Test-/Entwickler-Launcher uebersetzt (#if SB_LAUNCHER_SELFTEST in launcher_account_net.c). Braucht die
 * Modul-Interna (static), deshalb eingebunden statt eigener Uebersetzungseinheit. ASCII. */

/* ====================================================================== Selbsttest */
typedef struct {
    int port;
    char req[600], req2[600]; /* req2: zweite Verbindung danach ("" = keine) */
} loop_cli_t;

static void loop_send1(int port, const char *req)
{
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    struct sockaddr_in a;
    char buf[2048];
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons((u_short)port);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (s != INVALID_SOCKET && connect(s, (struct sockaddr *)&a, sizeof a) == 0) {
        send(s, req, (int)strlen(req), 0);
        recv(s, buf, sizeof buf, 0);
    }
    if (s != INVALID_SOCKET) closesocket(s);
}

static DWORD WINAPI loop_client(LPVOID p)
{
    loop_cli_t *lc = (loop_cli_t *)p;
    loop_send1(lc->port, lc->req);
    if (lc->req2[0]) loop_send1(lc->port, lc->req2);
    return 0;
}

static int loop_case2(const char *req, const char *req2, const char *state, int timeout_ms, char *code, size_t ccap,
                      char *err, size_t ecap)
{
    loop_cli_t lc;
    HANDLE th;
    long long s = lacc_loop_open(0, &lc.port);
    int rc;
    if (s < 0) return fail(err, ecap, "open");
    strcpy_s(lc.req, sizeof lc.req, req);
    strcpy_s(lc.req2, sizeof lc.req2, req2 ? req2 : "");
    th = CreateThread(NULL, 0, loop_client, &lc, 0, NULL);
    rc = lacc_loop_wait(s, state, timeout_ms, NULL, code, ccap, err, ecap);
    if (th) {
        WaitForSingleObject(th, 5000);
        CloseHandle(th);
    }
    lacc_loop_close(s);
    return rc;
}

static int loop_case(const char *req, const char *state, char *code, size_t ccap, char *err, size_t ecap)
{
    return loop_case2(req, NULL, state, 5000, code, ccap, err, ecap);
}

void lacc_selftest(int *pass, int *fail_n)
{
    char why[300] = "", h[80], c[64];
    uint8_t K[32], G[32], d[32], k16[16];
    uint32_t acc = 0;
    int i;
#define ST_RESULT(name)                                       \
    do {                                                      \
        if (why[0]) {                                         \
            printf("FAIL %s: %s\n", name, why);               \
            (*fail_n)++;                                      \
        } else {                                              \
            printf("PASS %s\n", name);                        \
            (*pass)++;                                        \
        }                                                     \
        why[0] = '\0';                                        \
    } while (0)

    /* 1: Testvektoren (RFC 4231 + eigene, mit Python hmac/hashlib/base64 nachgerechnet) */
    lacc_hmac((const uint8_t *)"Jefe", 4, "what do ya want for nothing?", 28, d);
    lacc_hex(d, 32, h);
    if (strcmp(h, "5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843") != 0)
        strcpy_s(why, sizeof why, "HMAC RFC4231 #2");
    {
        uint8_t big[131];
        static const char m[] = "Test Using Larger Than Block-Size Key - Hash Key First";
        memset(big, 0xaa, sizeof big);
        lacc_hmac(big, sizeof big, m, sizeof m - 1, d);
        lacc_hex(d, 32, h);
        if (!why[0] && strcmp(h, "60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54") != 0)
            strcpy_s(why, sizeof why, "HMAC RFC4231 #6 (langer Schluessel)");
    }
    for (i = 0; i < 32; i++) K[i] = (uint8_t)i;
    lacc_game_key(K, 42, 1700000000LL, G);
    lacc_hex(G, 32, h);
    if (!why[0] && strcmp(h, "ac52b91d5d8374dd9c6087ca976814c887165cd602650d2ab55ba7c525995153") != 0)
        strcpy_s(why, sizeof why, "Spielschluessel G");
    lacc_api_proof(K, "status", "00112233445566778899aabbccddeeff", 42, h);
    if (!why[0] && strcmp(h, "b27dd17e05e63585666d98ab7ce4fed1278520b67dc5b386d3fd01e0d02e5aee") != 0)
        strcpy_s(why, sizeof why, "API-Beweis");
    lacc_auth_proof(G, "00112233445566778899aabbccddeeff", 7, h);
    if (!why[0] && strcmp(h, "460be8bb42f5853fef1c72cbcb50f15d6b64ff8db2c8988f68aa54ce69c09791") != 0)
        strcpy_s(why, sizeof why, "Spiel-Beweis (auth)");
    lacc_recovery_code(42, K, c, sizeof c);
    if (!why[0] && strcmp(c, "AAAA-AKQA-AEBA-GBAF-AYDQ-QCIK-BMGA-2DQP") != 0)
        _snprintf_s(why, sizeof why, _TRUNCATE, "Wiederherstellungscode %s", c);
    pkce_challenge("dBjftJeZ4CVP-mB92K27uhbUJU1p1r_wW1gFWFOEjXk", h);
    if (!why[0] && strcmp(h, "E9Melhoa2OwvFrEMTJguCHaoeK1t8URWbuGJSstw-cM") != 0)
        strcpy_s(why, sizeof why, "PKCE S256 (RFC 7636 Anhang B)");
    {
        lacc_store_t st;
        char a[160], gh[65];
        memset(&st, 0, sizeof st);
        st.have = 1;
        st.account = 42;
        memcpy(st.key, K, 32);
        lacc_game_auth(&st, 1700000000LL - LACC_GAME_TTL, a, sizeof a);
        lacc_hex(G, 32, gh);
        _snprintf_s(h, sizeof h, _TRUNCATE, "42:1700000000:%s", gh);
        {   /* W826: dahinter ":<PC-Hash>", wenn dieser PC einen hat */
            char hw[65], h2[160];
            if (lhw_pc_hash(hw, NULL)) {
                _snprintf_s(h2, sizeof h2, _TRUNCATE, "%s:%s", h, hw);
                if (!why[0] && strcmp(a, h2) != 0) strcpy_s(why, sizeof why, "SB_LOC_AUTH-Format (mit PC-Hash)");
            } else if (!why[0] && strcmp(a, h) != 0) {
                strcpy_s(why, sizeof why, "SB_LOC_AUTH-Format");
            }
        }
    }
    ST_RESULT("W328 account: HMAC-SHA256 (RFC 4231), game key G, API/auth proofs, recovery code, PKCE S256 (vectors from Python)");

    /* W826 HW-BIND: PC-Hash (rein, Vektoren aus Python), GUID-/SMBIOS-Lesung mit Grenzfaellen und Fuzz, hw-Feld */
    {
        static const uint8_t u16[16] = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15};
        static const char hx[] = "f2fa80646045f5a94494b42996e87716962a362a1a84d37378e7d456b2df383f";
        char o[65], g[37], b[400];
        uint8_t blob[160], uu[16];
        size_t n, cut;
        unsigned lcg = 826u;
        int k;
        if (!lhw_derive("6f1d2a3b-0000-4000-8000-0123456789ab", NULL, o) ||
            strcmp(o, "f2fa80646045f5a94494b42996e87716962a362a1a84d37378e7d456b2df383f") != 0)
            strcpy_s(why, sizeof why, "Vektor GUID");
        if (!why[0] && (!lhw_derive("6f1d2a3b-0000-4000-8000-0123456789ab", u16, o) ||
                        strcmp(o, "c8c34bee9c3bb30559fdc5efc4c69c7e90eccbdefe491bbeaf72ad58496c4e6c") != 0))
            strcpy_s(why, sizeof why, "Vektor GUID+SMBIOS");
        if (!why[0] && (!lhw_derive("", u16, o) ||
                        strcmp(o, "0377deb79ebcb6f1d1650564de13340ea982a08c5559c8c9493b483cc8c1c2c0") != 0))
            strcpy_s(why, sizeof why, "Vektor nur SMBIOS");
        if (!why[0] && (!lhw_derive("00000007-0000-4000-8000-000000000000", NULL, o) ||
                        strcmp(o, "ff64f50aeb03d144ce0566fa8ea567616a432871cfd90d90b6a73d5e2a75933c") != 0))
            strcpy_s(why, sizeof why, "Vektor Test-Saat 7 (e2e)");
        {   /* M1: PC-Referenz (Vektor aus Python), ungueltige Eingaben -> "-" */
            char rf[20];
            if (!why[0] && (!lhw_ref_from_hash(hx, rf) || strcmp(rf, "4186-AD26-2782-0765") != 0))
                strcpy_s(why, sizeof why, "PC-Referenz Vektor");
            if (!why[0] && (lhw_ref_from_hash("F2FA80646045F5A94494B42996E87716962A362A1A84D37378E7D456B2DF383F", rf) ||
                            strcmp(rf, "-") != 0 || lhw_ref_from_hash(NULL, rf) || lhw_ref_from_hash("abc", rf)))
                strcpy_s(why, sizeof why, "PC-Referenz ungueltige Eingabe");
            if (!why[0] && (!lhw_pc_ref(rf) || strlen(rf) != 19 || rf[4] != '-'))
                strcpy_s(why, sizeof why, "PC-Referenz dieses PCs");
            {   /* R4: Uebersetzung nie als Formatstring - %s/%n bleiben Text, {ref} wird ersetzt */
                char t[128];
                lhw_fill_ref("a %s %n b {ref} c", "4186-AD26-2782-0765", t, sizeof t);
                if (!why[0] && strcmp(t, "a %s %n b 4186-AD26-2782-0765 c") != 0) strcpy_s(why, sizeof why, "Platzhalter {ref}");
                lhw_fill_ref("ohne", "X", t, sizeof t);
                if (!why[0] && strcmp(t, "ohne (X)") != 0) strcpy_s(why, sizeof why, "ohne Platzhalter");
                lhw_fill_ref("{ref}", "X", t, 2);
                if (!why[0] && strcmp(t, "X") != 0) strcpy_s(why, sizeof why, "Platzhalter Kuerzung");
            }
        }
        if (!why[0] && (lhw_derive("", NULL, o) || lhw_derive(NULL, NULL, o) || o[0]))
            strcpy_s(why, sizeof why, "ohne Merkmal muss es scheitern");
        /* GUID-Normalisierung */
        if (!why[0] && (!lhw_norm_guid(" {6F1D2A3B-0000-4000-8000-0123456789AB}\r\n", g) ||
                        strcmp(g, "6f1d2a3b-0000-4000-8000-0123456789ab") != 0))
            strcpy_s(why, sizeof why, "GUID mit Klammern/Grossbuchstaben/Leerraum");
        {
            static const char *const bad[] = {"", "6f1d2a3b00004000800001234567 89ab", "6f1d2a3b-0000-4000-8000-0123456789a",
                                              "6f1d2a3b-0000-4000-8000-0123456789abc", "6f1d2a3b-0000-4000-8000_0123456789ab",
                                              "6g1d2a3b-0000-4000-8000-0123456789ab", "{6f1d2a3b-0000-4000-8000-0123456789ab",
                                              "00000000-0000-0000-0000-000000000000", "6f1d2a3b-0000-4000-8000-0123456789ab\x01"};
            for (k = 0; k < (int)(sizeof bad / sizeof bad[0]) && !why[0]; k++) {
                if (lhw_norm_guid(bad[k], g) || g[0]) _snprintf_s(why, sizeof why, _TRUNCATE, "GUID ungueltig #%d angenommen", k);
            }
            if (!why[0] && lhw_norm_guid(NULL, g)) strcpy_s(why, sizeof why, "GUID NULL");
        }
        /* UUID-Plausibilitaet */
        memset(uu, 0, 16);
        if (!why[0] && lhw_uuid_plausible(uu)) strcpy_s(why, sizeof why, "UUID 00");
        memset(uu, 0xff, 16);
        if (!why[0] && lhw_uuid_plausible(uu)) strcpy_s(why, sizeof why, "UUID FF");
        {
            static const uint8_t ph[16] = {0x00, 0x02, 0x00, 0x03, 0x00, 0x04, 0x00, 0x05, 0, 6, 0, 7, 0, 8, 0, 9};
            if (!why[0] && lhw_uuid_plausible(ph)) strcpy_s(why, sizeof why, "UUID Platzhalter 03000200-...");
        }
        if (!why[0] && !lhw_uuid_plausible(u16)) strcpy_s(why, sizeof why, "UUID gueltig abgelehnt");
        /* synthetische SMBIOS-Tabelle: Typ 0 (mit Zeichenketten), Typ 1 (UUID), Typ 127 */
        memset(blob, 0, sizeof blob);
        n = 8;
        blob[n++] = 0; blob[n++] = 0x18; blob[n++] = 0; blob[n++] = 0;
        n += 0x18 - 4;
        memcpy(blob + n, "Vendor\0Ver\0\0", 12); /* zwei Zeichenketten, Ende = doppelte NUL */
        n += 12;
        blob[n++] = 1; blob[n++] = 0x1b; blob[n++] = 1; blob[n++] = 0;
        blob[n++] = 1; blob[n++] = 2; blob[n++] = 3; blob[n++] = 4;
        memcpy(blob + n, u16, 16);
        n += 16;
        n += 0x1b - 8 - 16;
        blob[n++] = 0; blob[n++] = 0;
        blob[n++] = 127; blob[n++] = 4; blob[n++] = 2; blob[n++] = 0; blob[n++] = 0; blob[n++] = 0;
        blob[1] = 2; blob[2] = 8;
        blob[4] = (uint8_t)(n - 8);
        if (!why[0] && (!lhw_smbios_uuid(blob, n, uu) || memcmp(uu, u16, 16) != 0))
            strcpy_s(why, sizeof why, "SMBIOS Typ 1 nicht gefunden");
        for (cut = 0; cut < n && !why[0]; cut++) { /* jede Abschneidung: nie ausserhalb lesen, nie falsches Ergebnis */
            uint8_t *c2 = (uint8_t *)malloc(cut ? cut : 1);
            if (!c2) break;
            memcpy(c2, blob, cut);
            if (lhw_smbios_uuid(c2, cut, uu) && memcmp(uu, u16, 16) != 0)
                _snprintf_s(why, sizeof why, _TRUNCATE, "SMBIOS abgeschnitten bei %u falsch", (unsigned)cut);
            free(c2);
        }
        blob[1] = 2; blob[2] = 0;
        if (!why[0] && lhw_smbios_uuid(blob, n, uu)) strcpy_s(why, sizeof why, "SMBIOS 2.0 hat kein UUID-Feld");
        blob[2] = 8;
        blob[8 + 1] = 3; /* Laenge < 4 */
        if (!why[0] && lhw_smbios_uuid(blob, n, uu)) strcpy_s(why, sizeof why, "SMBIOS Strukturlaenge < 4");
        blob[8 + 1] = 0x18;
        for (k = 0; k < 3000 && !why[0]; k++) { /* Zufallsbytes (fester Startwert): nur Absturzfreiheit + Plausibilitaet */
            size_t j, len = 8 + (lcg % (sizeof blob - 8));
            for (j = 0; j < len; j++) {
                lcg = lcg * 1103515245u + 12345u;
                blob[j] = (uint8_t)(lcg >> 16);
            }
            if (k & 1) { blob[1] = 3; blob[8] = 1; blob[9] = (uint8_t)(0x19 + (lcg & 7)); }
            if (lhw_smbios_uuid(blob, len, uu) && !lhw_uuid_plausible(uu)) strcpy_s(why, sizeof why, "Fuzz: Platzhalter durchgelassen");
        }
        /* hw-Feld im JSON-Rumpf */
        strcpy_s(b, sizeof b, "{}");
        if (!why[0] && (!lacc_body_add_hw(b, sizeof b, "f2fa80646045f5a94494b42996e87716962a362a1a84d37378e7d456b2df383f") ||
                        strcmp(b, "{\"hw\":\"f2fa80646045f5a94494b42996e87716962a362a1a84d37378e7d456b2df383f\"}") != 0))
            strcpy_s(why, sizeof why, "hw in leeren Rumpf");
        strcpy_s(b, sizeof b, "{\"code\":\"ABCD\"}");
        if (!why[0] && (!lacc_body_add_hw(b, sizeof b, hx) || strncmp(b, "{\"code\":\"ABCD\",\"hw\":\"", 21) != 0 ||
                        strlen(b) != 15 + 72))
            strcpy_s(why, sizeof why, "hw hinter weiteres Feld");
        strcpy_s(b, sizeof b, "{\"a\":1}");
        if (!why[0] && (!lacc_body_add_hw(b, sizeof b, "") || strcmp(b, "{\"a\":1}") != 0))
            strcpy_s(why, sizeof why, "ohne PC-Hash unveraendert");
        if (!why[0] && (lacc_body_add_hw(b, 7 + 72, hx) || strcmp(b, "{\"a\":1}") != 0))
            strcpy_s(why, sizeof why, "zu kleiner Puffer muss abgelehnt werden");
        if (!why[0] && (!lacc_body_add_hw(b, 7 + 73, hx) || strlen(b) != 7 + 72))
            strcpy_s(why, sizeof why, "genau passender Puffer");
        strcpy_s(b, sizeof b, "{\"a\":1}");
        if (!why[0] && (lacc_body_add_hw(b, sizeof b, "F2FA80646045F5A94494B42996E87716962A362A1A84D37378E7D456B2DF383F") ||
                        lacc_body_add_hw(b, sizeof b, "f2fa\"") || lacc_body_add_hw(b, sizeof b, "f2fa80646045f5a94494b42996e87716962a362a1a84d37378e7d456b2df383") ||
                        strcmp(b, "{\"a\":1}") != 0))
            strcpy_s(why, sizeof why, "ungueltiger PC-Hash muss abgelehnt werden (JSON-Einschleusung)");
        strcpy_s(b, sizeof b, "[1]");
        if (!why[0] && lacc_body_add_hw(b, sizeof b, hx)) strcpy_s(why, sizeof why, "kein Objekt-Rumpf");
        /* dieser PC: Hash vorhanden (Windows: MachineGuid), stabil, nur Hex klein; Quellen-Maske ohne Werte */
        {
            char h1[65], h2[65];
            int src = 0, src2 = 0, okh = lhw_pc_hash(h1, &src);
            if (!why[0] && okh) {
                if (!lhw_pc_hash(h2, &src2) || strcmp(h1, h2) != 0 || src != src2) strcpy_s(why, sizeof why, "PC-Hash nicht stabil");
                for (k = 0; k < 64 && !why[0]; k++) {
                    if (!((h1[k] >= '0' && h1[k] <= '9') || (h1[k] >= 'a' && h1[k] <= 'f'))) strcpy_s(why, sizeof why, "PC-Hash kein Hex");
                }
            }
            if (!why[0] && !okh) strcpy_s(why, sizeof why, "kein PC-Hash auf diesem Rechner (MachineGuid fehlt?)");
            printf("     W826 PC-Hash-Quellen: %s%s%s\n", (src & LHW_SRC_GUID) ? "MachineGuid " : "",
                   (src & LHW_SRC_SMBIOS) ? "SMBIOS-UUID " : "", (src & LHW_SRC_TEST) ? "Test-Saat" : "");
            SecureZeroMemory(h1, sizeof h1);
            SecureZeroMemory(h2, sizeof h2);
        }
    }
    ST_RESULT("W826 hw-bind: PC hash vectors (Python), GUID/SMBIOS parsing (truncation, placeholders, 3000 fuzz blobs), hw JSON field (injection, sizes), stable on this PC");

    /* 2: Base32-Rundweg + tolerantes Parsen, Namen/Login/Passwort */
    {
        uint8_t raw[23], back[32];
        char e[64];
        int n, len;
        for (len = 0; len <= 23 && !why[0]; len++) {
            for (i = 0; i < len; i++) raw[i] = (uint8_t)(i * 37 + len);
            lacc_b32_enc(raw, (size_t)len, e);
            n = lacc_b32_dec(e, back, sizeof back);
            if (n != len || memcmp(raw, back, (size_t)len) != 0)
                _snprintf_s(why, sizeof why, _TRUNCATE, "Rundweg Laenge %d", len);
        }
        if (!why[0] && (!lacc_recovery_parse(" aaaa-akqa-AEBA gbaf-aydq-qcik-bmga-2dqp ", &acc, k16) || acc != 42 ||
                        memcmp(k16, K, 16) != 0))
            strcpy_s(why, sizeof why, "tolerantes Parsen (klein, Leerzeichen, Striche)");
        if (!why[0] && (lacc_recovery_parse("AAAA-AKQA-AEB1", &acc, k16) || lacc_b32_dec("AB!C", back, 32) >= 0))
            strcpy_s(why, sizeof why, "ungueltiger Code angenommen");
        if (!why[0] && (!lacc_valid_name("Ace_1") || !lacc_valid_name("x y-z") || lacc_valid_name("") ||
                        lacc_valid_name("abcdefghijklmnopq") || lacc_valid_name("Guest-Ace") ||
                        lacc_valid_name("gast-x") || lacc_valid_name(" Ace") || lacc_valid_name("Ace ") || lacc_valid_name("A\xC3\xA4")))
            strcpy_s(why, sizeof why, "Pilotnamen-Regel");
        if (!why[0] && (!lacc_valid_login("abc") || lacc_valid_login("ab") || lacc_valid_login("a@b.c") ||
                        !lacc_valid_password("0123456789") || lacc_valid_password("012345678")))
            strcpy_s(why, sizeof why, "Login/Passwort-Regel");
    }
    ST_RESULT("W328 account: Base32 roundtrip 0..23 bytes, tolerant recovery parsing, name/login/password rules");

    /* 3: Pin-Vergleich (richtig/falsch/leer, zwei Pins, Normalisierung), Test-Ueberschreibung nur Loopback */
    {
        lacc_srv_t s;
        uint8_t sha[32];
        char keep_api[200] = "", keep_pin[200] = "";
        int had_api = u8_GetEnv("SB_STEELNET_API", keep_api, sizeof keep_api) > 0;
        int had_pin = u8_GetEnv("SB_STEELNET_PIN", keep_pin, sizeof keep_pin) > 0;
        for (i = 0; i < 32; i++) sha[i] = (uint8_t)(0xA0 + i);
        memset(&s, 0, sizeof s);
        if (lacc_pin_match(&s, sha)) strcpy_s(why, sizeof why, "leerer Pin passt");
        lacc_hex(sha, 32, s.pin2);
        if (!why[0] && !lacc_pin_match(&s, sha)) strcpy_s(why, sizeof why, "Pin2 passt nicht");
        sha[31] ^= 1;
        if (!why[0] && lacc_pin_match(&s, sha)) strcpy_s(why, sizeof why, "falscher Pin passt");
        if (!why[0] && (!norm_pin("A0:A1:A2:A3:A4:A5:A6:A7:A8:A9:AA:AB:AC:AD:AE:AF:B0:B1:B2:B3:B4:B5:B6:B7:B8:B9:BA:BB:BC:BD:BE:BF", h) ||
                        strcmp(h, "a0a1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebf") != 0 ||
                        norm_pin("abc", h) || norm_pin("zz", h)))
            strcpy_s(why, sizeof why, "Pin-Normalisierung");
        SetEnvironmentVariableA("SB_STEELNET_API", "10.0.0.5:47001"); /* kein Loopback: ignoriert */
        SetEnvironmentVariableA("SB_STEELNET_PIN", "a0a1a2a3a4a5a6a7a8a9aaabacadaeafb0b1b2b3b4b5b6b7b8b9babbbcbdbebf");
        lacc_server(&s);
        if (!why[0] && (s.test || strcmp(s.host, SB_STEELNET_HOST) != 0 || s.port != SB_STEELNET_API_PORT))
            strcpy_s(why, sizeof why, "Ueberschreibung mit fremder Adresse angenommen");
        SetEnvironmentVariableA("SB_STEELNET_API", "127.0.0.1:47123");
        if (!why[0] && (!lacc_server(&s) || !s.test || s.port != 47123 || strcmp(s.pin1, keep_pin[0] ? s.pin1 : s.pin1) != 0))
            strcpy_s(why, sizeof why, "Loopback-Ueberschreibung");
        SetEnvironmentVariableA("SB_STEELNET_API", had_api ? keep_api : NULL);
        SetEnvironmentVariableA("SB_STEELNET_PIN", had_pin ? keep_pin : NULL);
        if (!why[0] && !had_api && lacc_server(&s) != (SB_STEELNET_SPKI1[0] || SB_STEELNET_SPKI2[0]))
            strcpy_s(why, sizeof why, "Standard-Konfiguration (leerer Pin = aus)");
        {
            lacc_resp_t r;
            memset(&s, 0, sizeof s);
            strcpy_s(s.host, sizeof s.host, "127.0.0.1");
            s.port = 9;
            if (!why[0] && (lacc_http(&s, "GET", "/v1/info", NULL, &r) == 0 || strcmp(r.error, "off") != 0))
                strcpy_s(why, sizeof why, "ohne Pin kein Netzzugriff");
        }
    }
    ST_RESULT("W328 account: certificate pin compare (match/mismatch/empty, two pins, normalising), override loopback only, no pin = off");

    /* 4: DPAPI-Rundweg im Temp-Profilordner; Datei ohne Klartext; kaputt = unlesbar; vergessen */
    {
        char tmp[1024], dir[1100], path[1200], kh[65];
        lacc_store_t a, b;
        uint8_t buf[4096];
        size_t n = 0;
        FILE *f = NULL;
        u8_GetTempPath(tmp, sizeof tmp);
        _snprintf_s(dir, sizeof dir, _TRUNCATE, "%sw328_acc\\profil", tmp);
        lacc_store_forget(dir);
        memset(&a, 0, sizeof a);
        a.have = 1;
        a.account = 4242;
        a.gen = 3;
        strcpy_s(a.name, sizeof a.name, "Test Pilot");
        strcpy_s(a.host, sizeof a.host, "127.0.0.1:47001");
        for (i = 0; i < 32; i++) a.key[i] = (uint8_t)(0x5A ^ i);
        if (lacc_store_load(dir, &b) != 0) strcpy_s(why, sizeof why, "leerer Ordner != kein Konto");
        if (!why[0] && lacc_store_save(dir, &a) != 0) strcpy_s(why, sizeof why, "speichern");
        if (!why[0] && (lacc_store_load(dir, &b) != 1 || b.account != 4242 || b.gen != 3 ||
                        strcmp(b.name, "Test Pilot") != 0 || memcmp(b.key, a.key, 32) != 0 ||
                        strcmp(b.host, a.host) != 0))
            strcpy_s(why, sizeof why, "Rundweg");
        lacc_store_path(dir, path, sizeof path);
        if (!why[0] && u8_fopen_s(&f, path, "rb") == 0 && f) {
            n = fread(buf, 1, sizeof buf - 1, f);
            fclose(f);
            buf[n] = 0;
            lacc_hex(a.key, 32, kh);
            for (i = 0; i + 4 <= (int)n && !why[0]; i++) {
                if (memcmp(buf + i, "Test", 4) == 0 || memcmp(buf + i, kh, 4) == 0 || memcmp(buf + i, "key=", 4) == 0)
                    strcpy_s(why, sizeof why, "Klartext in der Datei");
            }
        }
        if (!why[0] && n > 40) { /* ein Byte kippen -> unlesbar (kein Absturz, kein Konto) */
            buf[n / 2] ^= 0x55;
            if (u8_fopen_s(&f, path, "wb") == 0 && f) {
                fwrite(buf, 1, n, f);
                fclose(f);
            }
            if (lacc_store_load(dir, &b) != -1 || b.have) strcpy_s(why, sizeof why, "kaputte Datei angenommen");
        }
        if (!why[0] && (lacc_store_forget(dir) != 0 || lacc_store_load(dir, &b) != 0))
            strcpy_s(why, sizeof why, "vergessen");
        _snprintf_s(path, sizeof path, _TRUNCATE, "%sw328_acc", tmp);
        {
            wchar_t w1[1200];
            u8_to_w(dir, w1, 1200);
            RemoveDirectoryW(w1);
            u8_to_w(path, w1, 1200);
            RemoveDirectoryW(w1);
        }
    }
    ST_RESULT("W328 account: DPAPI key store roundtrip in temp profile, no plaintext on disk, tampered file rejected, forget");

    /* 5: Loopback-Empfaenger (richtiger state, falscher state, Fehler, fremder Pfad wird uebergangen) */
    {
        char code[256], err[32];
        if (loop_case("GET /favicon.ico HTTP/1.1\r\nHost: x\r\n\r\n", "s1", code, sizeof code, err, sizeof err) == 0 ||
            strcmp(err, "timeout") != 0)
            _snprintf_s(why, sizeof why, _TRUNCATE, "fremder Pfad: %s", err);
        if (!why[0] && (loop_case("GET /discord?code=abc%2D123&state=0123abcd HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n",
                                  "0123abcd", code, sizeof code, err, sizeof err) != 0 ||
                        strcmp(code, "abc-123") != 0))
            _snprintf_s(why, sizeof why, _TRUNCATE, "gueltige Rueckleitung: %s", err);
        /* W329: fremde Anfrage (falscher/fehlender state, auch mit error=) wird abgelehnt, bricht aber nicht ab */
        if (!why[0] && (loop_case2("GET /discord?code=abc&state=evil HTTP/1.1\r\n\r\n", NULL, "0123abcd", 1500, code,
                                   sizeof code, err, sizeof err) == 0 ||
                        strcmp(err, "timeout") != 0))
            strcpy_s(why, sizeof why, "falscher state angenommen");
        if (!why[0] && (loop_case2("GET /discord?code=abc HTTP/1.1\r\n\r\n", NULL, "0123abcd", 1500, code, sizeof code,
                                   err, sizeof err) == 0 ||
                        strcmp(err, "timeout") != 0))
            strcpy_s(why, sizeof why, "fehlender state angenommen");
        if (!why[0] && (loop_case2("GET /discord?code=EVIL&state=guess HTTP/1.1\r\n\r\n",
                                   "GET /discord?code=good&state=0123abcd HTTP/1.1\r\n\r\n", "0123abcd", 5000, code,
                                   sizeof code, err, sizeof err) != 0 ||
                        strcmp(code, "good") != 0))
            _snprintf_s(why, sizeof why, _TRUNCATE, "CSRF: fremde Rueckleitung ersetzt/bricht echte ab (%s)", err);
        if (!why[0] && (loop_case2("GET /discord?error=access_denied HTTP/1.1\r\n\r\n",
                                   "GET /discord?code=good&state=0123abcd HTTP/1.1\r\n\r\n", "0123abcd", 5000, code,
                                   sizeof code, err, sizeof err) != 0 ||
                        strcmp(code, "good") != 0))
            _snprintf_s(why, sizeof why, _TRUNCATE, "fremdes error= ohne state bricht ab (%s)", err);
        if (!why[0]) {
            char big[600];
            memset(big, 'A', sizeof big - 1);
            memcpy(big, "GET /discord?code=", 18);
            big[sizeof big - 1] = '\0';
            if (loop_case2(big, "GET /discord?code=ok2&state=0123abcd HTTP/1.1\r\n\r\n", "0123abcd", 8000, code,
                           sizeof code, err, sizeof err) != 0 ||
                strcmp(code, "ok2") != 0)
                _snprintf_s(why, sizeof why, _TRUNCATE, "lange Anfrage ohne Zeilenende (%s)", err);
        }
        if (!why[0] && (loop_case("GET /discord?error=access_denied&state=0123abcd HTTP/1.1\r\n\r\n", "0123abcd", code,
                                  sizeof code, err, sizeof err) == 0 ||
                        strcmp(err, "denied") != 0))
            strcpy_s(why, sizeof why, "Abbruch nicht erkannt");
        if (!why[0] && (redirect_port("http://127.0.0.1:47090/discord") != 47090 ||
                        redirect_port("http://evil.example:47090/discord") != 0 ||
                        redirect_port("http://127.0.0.1:47090/discord?x") != 0))
            strcpy_s(why, sizeof why, "Rueckleitungs-URI");
        {
            char b[256], keep[256] = "";
            int had = u8_GetEnv("SB_DISCORD_AUTHORIZE", keep, sizeof keep) > 0;
            SetEnvironmentVariableA("SB_DISCORD_AUTHORIZE", "https://evil.example/authorize");
            authorize_base(b, sizeof b);
            if (!why[0] && strcmp(b, SB_DISCORD_AUTHORIZE_URL) != 0) strcpy_s(why, sizeof why, "fremde Autorisierungs-URL");
            SetEnvironmentVariableA("SB_DISCORD_AUTHORIZE", "http://127.0.0.1:5555/oauth2/authorize");
            authorize_base(b, sizeof b);
            if (!why[0] && strcmp(b, "http://127.0.0.1:5555/oauth2/authorize") != 0)
                strcpy_s(why, sizeof why, "Loopback-Autorisierung (Test)");
            SetEnvironmentVariableA("SB_DISCORD_AUTHORIZE", had ? keep : NULL);
        }
    }
    ST_RESULT("W328 account: Discord loopback redirect (code ok, wrong/missing state rejected without aborting (W329 CSRF), denied, other paths skipped, slow/long request), fixed authorize URL");

    /* 6: Kindprozess-Umgebung: genau ein SB_LOC_AUTH, eigener Prozess unveraendert, kein K */
    {
        wchar_t *blk, *p;
        char val[160], kh[65], u8[2048], own[8];
        int nauth = 0, ntot = 0, nparent = 0;
        lacc_store_t st;
        wchar_t *penv = GetEnvironmentStringsW();
        for (p = penv; p && *p; p += wcslen(p) + 1) {
            if (_wcsnicmp(p, L"SB_LOC_AUTH=", 12) != 0) nparent++;
        }
        if (penv) FreeEnvironmentStringsW(penv);
        memset(&st, 0, sizeof st);
        st.have = 1;
        st.account = 42;
        memcpy(st.key, K, 32);
        lacc_game_auth(&st, 1700000000LL - LACC_GAME_TTL, val, sizeof val);
        lacc_hex(K, 32, kh);
        blk = lacc_env_block(LACC_ENV_AUTH, val);
        if (!blk) strcpy_s(why, sizeof why, "kein Block");
        for (p = blk; p && *p && !why[0]; p += wcslen(p) + 1) {
            w_to_u8(p, u8, sizeof u8);
            ntot++;
            if (strncmp(u8, "SB_LOC_AUTH=", 12) == 0) {
                nauth++;
                if (strcmp(u8 + 12, val) != 0) strcpy_s(why, sizeof why, "Wert falsch");
            }
            if (strstr(u8, kh) || strstr(u8, "steelnet_account")) strcpy_s(why, sizeof why, "Geheimnis im Block");
        }
        free(blk);
        if (!why[0] && (nauth != 1 || ntot != nparent + 1))
            _snprintf_s(why, sizeof why, _TRUNCATE, "SB_LOC_AUTH %d-mal, %d Eintraege (Eltern %d)", nauth, ntot, nparent);
        if (!why[0] && GetEnvironmentVariableA(LACC_ENV_AUTH, own, sizeof own) > 0)
            strcpy_s(why, sizeof why, "eigene Umgebung veraendert");
        if (!why[0] && (strncmp(val, "42:1700000000:", 14) != 0 || strstr(val, kh)))
            strcpy_s(why, sizeof why, "Uebergabe enthaelt K");
    }
    ST_RESULT("W328 account: child env block has exactly one SB_LOC_AUTH (account:exp:G), never K, launcher env unchanged");

    /* 6b: W344 Loeschen des ganzen Blocks (vorher nur der erste Eintrag bis zum ersten Nullzeichen) */
    {
        static const wchar_t kBlk[] = L"A=1\0SB_LOC_AUTH=42:1:ab\0Z=9\0"; /* + implizite Null = doppelte Null */
        wchar_t b[64];
        size_t i, n = sizeof kBlk / sizeof kBlk[0], nz = 0;
        memcpy(b, kBlk, sizeof kBlk);
        b[n] = L'x'; /* Waechter hinter dem Block bleibt */
        if (lacc_env_len(b) != n || lacc_env_len(NULL) != 0 || lacc_env_len(L"") != 1)
            _snprintf_s(why, sizeof why, _TRUNCATE, "Laenge %u statt %u", (unsigned)lacc_env_len(b), (unsigned)n);
        lacc_env_wipe(b);
        for (i = 0; i < n; i++) nz += b[i] != 0;
        if (!why[0] && (nz || b[n] != L'x')) _snprintf_s(why, sizeof why, _TRUNCATE, "%u Zeichen uebrig", (unsigned)nz);
        lacc_env_free(NULL);
    }
    ST_RESULT("W344 account: child env block wiped up to the double NUL (all entries, incl. SB_LOC_AUTH)");

    /* 7: W329 Haertung: JSON-Leser am Pufferende, Pilotname mit Steuerzeichen in der Kontodatei abgelehnt */
    {
        char o[16], tmp[1024], dir[1100];
        lacc_store_t a, b;
        static const char trail[] = "{\"error\":\"ab\\"; /* endet mit Backslash */
        if (lacc_js_str(trail, "error", o, sizeof o) != 0 || strcmp(o, "ab") != 0)
            strcpy_s(why, sizeof why, "JSON: Backslash am Ende");
        if (!why[0] && (!lacc_js_str("{\"n\":\"a\\u0000b\"}", "n", o, sizeof o) || strcmp(o, "a?b") != 0))
            strcpy_s(why, sizeof why, "JSON: \\u0000 kuerzt den Wert");
        u8_GetTempPath(tmp, sizeof tmp);
        _snprintf_s(dir, sizeof dir, _TRUNCATE, "%sw329_acc", tmp);
        memset(&a, 0, sizeof a);
        a.have = 1;
        a.account = 7;
        strcpy_s(a.name, sizeof a.name, "Ace;loc_x=1");
        strcpy_s(a.host, sizeof a.host, "127.0.0.1:1");
        if (!why[0] && (lacc_store_save(dir, &a) != 0 || lacc_store_load(dir, &b) != -1 || b.have))
            strcpy_s(why, sizeof why, "Kontodatei mit unzulaessigem Pilotnamen angenommen");
        lacc_store_forget(dir);
        {
            wchar_t w1[1200];
            u8_to_w(dir, w1, 1200);
            RemoveDirectoryW(w1);
        }
    }
    ST_RESULT("W329 account hardening: JSON reader stops at buffer end, \\u0000 not truncating, pilot name with ';'/control chars rejected from key file");

    /* 7b: Live-Zahlen aus /v1/info ("online"-Objekt), alte Server ohne Objekt, Schluessel ausserhalb, Unsinn */
    {
        static const struct {
            const char *body;
            int has, pl, lb, gm;
        } kCase[] = {
            { "{\"ok\":true,\"version\":\"0.2.0\"}", 0, 0, 0, 0 }, /* alter Server */
            { "{\"ok\":true,\"online\":{\"players\":5,\"lobbies\":2,\"games\":1,\"games_today\":14,\"peak_7d\":9}}", 1, 5, 2, 1 },
            { "{\"ok\":true,\"online\": { \"games\" : 0 , \"players\":0,\"lobbies\":0 } ,\"version\":\"x\"}", 1, 0, 0, 0 },
            { "{\"ok\":true,\"players\":7,\"online\":{\"lobbies\":1,\"games\":1}}", 0, 0, 0, 0 }, /* players ausserhalb */
            { "{\"ok\":true,\"online\":{\"players\":-1,\"lobbies\":0,\"games\":0}}", 0, 0, 0, 0 },
            { "{\"ok\":true,\"online\":{\"players\":\"5\",\"lobbies\":0,\"games\":0}}", 0, 0, 0, 0 },
            { "{\"ok\":true,\"online\":true}", 0, 0, 0, 0 },
            { "{\"ok\":true,\"online\":{\"players\":3,\"lobbies\":1,\"games\":0", 0, 0, 0, 0 }, /* abgeschnitten */
            { "{\"ok\":true,\"online\":{\"m\":\"}\",\"players\":4,\"lobbies\":1,\"games\":2}}", 1, 4, 1, 2 }, /* } im Text */
        };
        int k;
        for (k = 0; k < (int)(sizeof kCase / sizeof kCase[0]) && !why[0]; k++) {
            lacc_probe_t pr;
            memset(&pr, 0x5A, sizeof pr);
            probe_counts(kCase[k].body, &pr);
            if (pr.has_counts != kCase[k].has || pr.players != kCase[k].pl || pr.lobbies != kCase[k].lb ||
                pr.games != kCase[k].gm)
                _snprintf_s(why, sizeof why, _TRUNCATE, "Fall %d: has %d %d/%d/%d", k, pr.has_counts, pr.players,
                            pr.lobbies, pr.games);
        }
    }
    ST_RESULT("SNP-COUNTS account: live counts from /v1/info (online object only, old server without it, bad values ignored)");

    /* 7c: W421 LOC-VERSION-GATE: min_client_version aus /v1/info strikt (X.Y.Z), sonst leer; Vergleich sb_netver_* */
    {
        static char longv[200];
        static const struct {
            const char *body, *want;
        } kMv[] = {
            { "{\"ok\":true,\"version\":\"0.2.0\"}", "" }, /* alter Server ohne Feld */
            { "{\"ok\":true,\"min_client_version\":\"0.3.2\"}", "0.3.2" },
            { "{\"ok\":true,\"min_client_version\" : \"10.20.3000\" ,\"x\":1}", "10.20.3000" },
            { "{\"ok\":true,\"min_client_version\":\"\"}", "" },       /* leer = keine Mindestversion */
            { "{\"ok\":true,\"min_client_version\":\"1.2\"}", "" },
            { "{\"ok\":true,\"min_client_version\":\"abc\"}", "" },
            { "{\"ok\":true,\"min_client_version\":\"1.2.3.4\"}", "" },
            { "{\"ok\":true,\"min_client_version\":\"0.3.2-beta\"}", "" },
            { "{\"ok\":true,\"min_client_version\":\" 0.3.2\"}", "" },
            { "{\"ok\":true,\"min_client_version\":\"12345.0.0\"}", "" },
            { "{\"ok\":true,\"min_client_version\":\"1..2\"}", "" },
            { "{\"ok\":true,\"min_client_version\":\".1.2\"}", "" },
            { "{\"ok\":true,\"min_client_version\":0.3}", "" },          /* Zahl statt Text */
            { "{\"ok\":true,\"min_client_version\":\"0.3.2", "" },        /* abgeschnitten */
            { "{\"ok\":true,\"min_client_version\":\"0.3.\\u0032\"}", "0.3.2" }, /* Escape wie jeder JSON-Text */
        };
        static const struct {
            const char *own, *min;
            int out;
        } kCmp[] = {
            { "0.3.1", "0.3.2", 1 }, { "0.3.2", "0.3.2", 0 }, { "0.3.10", "0.3.2", 0 }, { "0.3.2", "0.3.10", 1 },
            { "0.4.0", "0.3.9", 0 }, { "0.9.9", "1.0.0", 1 }, { "0.3.2", "", 0 }, { "0.3.2", "1.2", 0 },
            { "0.3.2", "abc", 0 }, { "", "9.9.9", 0 }, { "dev", "9.9.9", 0 },
        };
        int k;
        for (k = 0; k < (int)(sizeof kMv / sizeof kMv[0]) && !why[0]; k++) {
            lacc_probe_t pr;
            memset(&pr, 0x5A, sizeof pr);
            probe_minver(kMv[k].body, &pr);
            if (strcmp(pr.min_ver, kMv[k].want) != 0)
                _snprintf_s(why, sizeof why, _TRUNCATE, "W421 Feld %d: '%.15s'", k, pr.min_ver);
        }
        if (!why[0]) { /* sehr lang: 1.1.1.1... bzw. 0000...1.2.3 - Laengengrenze, nie gekuerzt gueltig */
            lacc_probe_t pr;
            char body[300];
            memset(longv, '1', sizeof longv - 1);
            longv[1] = longv[3] = '.';
            longv[sizeof longv - 1] = '\0';
            _snprintf_s(body, sizeof body, _TRUNCATE, "{\"ok\":true,\"min_client_version\":\"%s\"}", longv);
            probe_minver(body, &pr);
            if (pr.min_ver[0]) _snprintf_s(why, sizeof why, _TRUNCATE, "W421 lang: '%.15s'", pr.min_ver);
        }
        for (k = 0; k < (int)(sizeof kCmp / sizeof kCmp[0]) && !why[0]; k++) {
            if (sb_netver_outdated(kCmp[k].own, kCmp[k].min) != kCmp[k].out)
                _snprintf_s(why, sizeof why, _TRUNCATE, "W421 Vergleich %s < %s", kCmp[k].own, kCmp[k].min);
        }
    }
    ST_RESULT("W421 account: min_client_version from /v1/info strict X.Y.Z (missing/empty/1.2/abc/long ignored), compare");

    /* 8: W332 Discord-Empfaenger ohne Socket (loop_parse, gefuzzt in tests/fuzz/proj_launcher discord_loop) */
    {
        static const char S[] = "0123456789abcdef0123456789abcdef";
        static char big[4096];
        char path[2048], code[512], rq[256];
        const char *r1 = "GET /favicon.ico HTTP/1.1\r\n\r\n", *r2 = "GET /discordX?state=x HTTP/1.1\r\n\r\n";
        if (loop_parse(r1, (int)strlen(r1), S, path, sizeof path, code, sizeof code) != LOOP_P_404 ||
            loop_parse(r2, (int)strlen(r2), S, path, sizeof path, code, sizeof code) != LOOP_P_404 ||
            loop_parse("GET ", 4, S, path, sizeof path, code, sizeof code) != LOOP_P_404)
            strcpy_s(why, sizeof why, "fremder Pfad nicht 404");
        _snprintf_s(rq, sizeof rq, _TRUNCATE, "GET /discord?code=abc&state=%.31s0 HTTP/1.1\r\n\r\n", S);
        if (!why[0] && (loop_parse(rq, (int)strlen(rq), S, path, sizeof path, code, sizeof code) != LOOP_P_FOREIGN ||
                        code[0] || loop_parse(rq, (int)strlen(rq), NULL, path, sizeof path, code, sizeof code) !=
                                       LOOP_P_FOREIGN))
            strcpy_s(why, sizeof why, "falscher/fehlender state angenommen");
        _snprintf_s(rq, sizeof rq, _TRUNCATE, "GET /discord?error=access_denied&state=%s HTTP/1.1\r\n\r\n", S);
        if (!why[0] && loop_parse(rq, (int)strlen(rq), S, path, sizeof path, code, sizeof code) != LOOP_P_DENIED)
            strcpy_s(why, sizeof why, "error= nicht erkannt");
        _snprintf_s(rq, sizeof rq, _TRUNCATE, "GET /discord?state=%s&code=a%%2Bb+c%%zz HTTP/1.1\r\n\r\n", S);
        if (!why[0] && (loop_parse(rq, (int)strlen(rq), S, path, sizeof path, code, sizeof code) != LOOP_P_CODE ||
                        strcmp(code, "a+b c%zz") != 0))
            strcpy_s(why, sizeof why, "code-Dekodierung");
        memset(big, 'A', sizeof big - 1); /* volle 4095 Byte (recv-Grenze), Pfad laenger als path */
        memcpy(big, "GET /discord?state=", 19);
        big[sizeof big - 1] = '\0';
        if (!why[0] && loop_parse(big, (int)sizeof big - 1, S, path, sizeof path, code, sizeof code) != LOOP_P_FOREIGN)
            strcpy_s(why, sizeof why, "uebergrosse Anfrage");
    }
    ST_RESULT("W332 account: Discord loopback parser without socket (foreign paths 404, wrong/missing state, error=, %-decoding, 4 KB request)");

    /* W487 LIVE-GAMERTAG: lokale Regel (Grenzfaelle), Rumpf create/gamertag_check (Maskierung), Parser status/
     * gamertag_check/gamertag_set inkl. gamertag_refused/change_limit, kein Netz bei ungueltigem Gamertag */
    {
        static const char *const kOk[] = { "A", "Ace Pilot", "abcdefghijklmno", "Z9 9 9", "a1" };
        static const char *const kBad[] = { "", "1Ace", " Ace", "Ace ", "Ace  Pilot", "abcdefghijklmnop", "Ace_Pilot",
                                            "Ace-1", "\xC3\xA4" "bc", "Ace\tX", "Ace;x" };
        char b[256], e2[64];
        lacc_status_t so;
        lacc_gtcheck_t gc;
        lacc_gtset_t gs;
        lacc_srv_t off;
        for (i = 0; i < (int)(sizeof kOk / sizeof kOk[0]) && !why[0]; i++)
            if (!lacc_valid_gamertag(kOk[i])) _snprintf_s(why, sizeof why, _TRUNCATE, "gueltig abgelehnt: '%s'", kOk[i]);
        for (i = 0; i < (int)(sizeof kBad / sizeof kBad[0]) && !why[0]; i++)
            if (lacc_valid_gamertag(kBad[i])) _snprintf_s(why, sizeof why, _TRUNCATE, "ungueltig angenommen: '%s'", kBad[i]);
        if (!why[0] && lacc_valid_gamertag(NULL)) strcpy_s(why, sizeof why, "NULL angenommen");
        lacc_create_body("Ace Pilot", "Ace Pilot", b, sizeof b);
        if (!why[0] && strcmp(b, "{\"name\":\"Ace Pilot\",\"gamertag\":\"Ace Pilot\"}") != 0)
            _snprintf_s(why, sizeof why, _TRUNCATE, "create-Rumpf '%s'", b);
        lacc_create_body("Ace", "a\"b\\c", b, sizeof b); /* Maskierung (Rumpf bleibt gueltiges JSON) */
        if (!why[0] && strcmp(b, "{\"name\":\"Ace\",\"gamertag\":\"a\\\"b\\\\c\"}") != 0)
            _snprintf_s(why, sizeof why, _TRUNCATE, "create-Rumpf maskiert '%s'", b);
        if (!why[0] && (!lacc_js_str(b, "gamertag", e2, sizeof e2) || strcmp(e2, "a\"b\\c") != 0))
            strcpy_s(why, sizeof why, "create-Rumpf Rundlauf");
        lacc_create_body("Ace", "", b, sizeof b);
        if (!why[0] && strcmp(b, "{\"name\":\"Ace\"}") != 0) _snprintf_s(why, sizeof why, _TRUNCATE, "create ohne Gamertag '%s'", b);
        lacc_gtcheck_body("Ace", NULL, b, sizeof b);
        if (!why[0] && strcmp(b, "{\"gamertag\":\"Ace\"}") != 0) _snprintf_s(why, sizeof why, _TRUNCATE, "check-Rumpf '%s'", b);
        lacc_gtcheck_body(NULL, "Ace Pilot", b, sizeof b);
        if (!why[0] && strcmp(b, "{\"suggest\":\"Ace Pilot\"}") != 0) _snprintf_s(why, sizeof why, _TRUNCATE, "suggest-Rumpf '%s'", b);
        lacc_gtcheck_body("Ace", "Ace", b, sizeof b);
        if (!why[0] && strcmp(b, "{\"gamertag\":\"Ace\",\"suggest\":\"Ace\"}") != 0) strcpy_s(why, sizeof why, "check+suggest-Rumpf");
        /* status: neuer Server, aelterer Server (ohne Felder), kaputter Gamertag */
        lacc_status_parse("{\"ok\":true,\"discord\":true,\"login\":false,\"gen\":2,\"gamertag\":\"Ace Pilot\","
                          "\"gamertag_next_change\":1764000000,\"gamertag_change_days\":7,\"gamertag_state\":\"ok\"}", &so);
        if (!why[0] && (!so.discord || so.gen != 2 || strcmp(so.gamertag, "Ace Pilot") != 0 || so.gt_next != 1764000000LL ||
                        so.gt_days != 7 || strcmp(so.gt_state, "ok") != 0))
            strcpy_s(why, sizeof why, "status (neu)");
        lacc_status_parse("{\"ok\":true,\"discord\":false,\"login\":true,\"login_name\":\"x\"}", &so);
        if (!why[0] && (so.gamertag[0] || so.gt_next || so.gt_days != 7 || so.gt_state[0] || !so.login))
            strcpy_s(why, sizeof why, "status (alter Server)");
        lacc_status_parse("{\"ok\":true,\"gamertag\":\"1;rm\",\"gamertag_state\":\"Off!\",\"gamertag_change_days\":-3}", &so);
        if (!why[0] && (so.gamertag[0] || so.gt_state[0] || so.gt_days != 7)) strcpy_s(why, sizeof why, "status (kaputte Werte)");
        lacc_status_parse("{\"ok\":true,\"gamertag\":\"\",\"gamertag_next_change\":0,\"gamertag_state\":\"unavailable\"}", &so);
        if (!why[0] && (so.gamertag[0] || so.gt_next || strcmp(so.gt_state, "unavailable") != 0))
            strcpy_s(why, sizeof why, "status (ohne Gamertag)");
        /* gamertag_check */
        if (!why[0] && (lacc_gtcheck_parse("{\"ok\":true,\"gamertag\":\"Ace\",\"valid\":true,\"available\":false,"
                                           "\"status\":\"taken\",\"suggestion\":\"\"}", &gc) != 0 ||
                        !gc.has_name || gc.available || !gc.valid || strcmp(gc.status, "taken") != 0 || gc.suggestion[0]))
            strcpy_s(why, sizeof why, "check taken");
        if (!why[0] && (lacc_gtcheck_parse("{\"ok\":true,\"suggestion\":\"Ace Pilot2\"}", &gc) != 0 || gc.has_name ||
                        strcmp(gc.suggestion, "Ace Pilot2") != 0))
            strcpy_s(why, sizeof why, "check suggest");
        if (!why[0] && (lacc_gtcheck_parse("{\"ok\":true,\"gamertag\":\"Ace\",\"valid\":true,\"available\":true,"
                                           "\"status\":\"ok\"}", &gc) != 0 || !gc.available))
            strcpy_s(why, sizeof why, "check frei");
        if (!why[0] && lacc_gtcheck_parse("{\"ok\":true,\"gamertag\":\"Ace\",\"valid\":true}", &gc) == 0)
            strcpy_s(why, sizeof why, "check ohne available angenommen");
        if (!why[0] && (lacc_gtcheck_parse("{\"ok\":true,\"gamertag\":\"1x\",\"valid\":true,\"available\":true,"
                                           "\"status\":\"ok\"}", &gc) != 0 || gc.available))
            strcpy_s(why, sizeof why, "check: ungueltiger Name als frei");
        if (!why[0] && (lacc_gtcheck_parse("{\"ok\":true,\"gamertag\":\"Ace\",\"valid\":false,\"available\":false,"
                                           "\"status\":\"invalid_characters\",\"suggestion\":\"Bad Name!\"}", &gc) != 0 ||
                        strcmp(gc.status, "invalid_characters") != 0 || gc.suggestion[0]))
            strcpy_s(why, sizeof why, "check invalid/kaputter Vorschlag");
        /* gamertag_set: Erfolg, gamertag_refused (taken, change_limit), create mit gamertag_error */
        lacc_gtset_parse("{\"ok\":true,\"gamertag\":\"Ace Pilot\",\"next_change_at\":1764600000}", &gs);
        if (!why[0] && (strcmp(gs.gamertag, "Ace Pilot") != 0 || gs.next_at != 1764600000LL || gs.status[0]))
            strcpy_s(why, sizeof why, "set ok");
        lacc_gtset_parse("{\"ok\":false,\"error\":\"gamertag_refused\",\"status\":\"change_limit\",\"next_change_at\":1764600000}", &gs);
        if (!why[0] && (strcmp(gs.status, "change_limit") != 0 || gs.next_at != 1764600000LL || gs.gamertag[0]))
            strcpy_s(why, sizeof why, "set change_limit");
        lacc_gtset_parse("{\"ok\":false,\"error\":\"gamertag_refused\",\"status\":\"similar\"}", &gs);
        if (!why[0] && (strcmp(gs.status, "similar") != 0 || gs.next_at)) strcpy_s(why, sizeof why, "set similar");
        lacc_gtset_parse("{\"ok\":true,\"account\":5,\"gamertag\":\"\",\"gamertag_error\":\"unavailable\"}", &gs);
        if (!why[0] && (gs.gamertag[0] || strcmp(gs.status, "unavailable") != 0)) strcpy_s(why, sizeof why, "create gamertag_error");
        if (!why[0] && (!lacc_gt_status_known("change_limit") || !lacc_gt_status_known("similar") || lacc_gt_status_known("x")))
            strcpy_s(why, sizeof why, "Statuscodes");
        /* ungueltiger Gamertag: lokal abgelehnt, ohne Netz (Dienst "aus" wuerde sonst "off" melden) */
        memset(&off, 0, sizeof off);
        if (!why[0] && (lacc_op_gamertag_set(&off, NULL, "1bad", &gs, e2, sizeof e2) == 0 || strcmp(e2, "invalid_gamertag") != 0))
            _snprintf_s(why, sizeof why, _TRUNCATE, "set lokal: '%s'", e2);
        if (!why[0] && (lacc_op_create_gt(&off, "", "Ace", "x ", NULL, &gs, e2, sizeof e2) == 0 ||
                        strcmp(e2, "invalid_gamertag") != 0))
            _snprintf_s(why, sizeof why, _TRUNCATE, "create lokal: '%s'", e2);
        if (!why[0] && (lacc_op_gamertag_check(&off, "Ace", NULL, &gc, e2, sizeof e2) == 0 || strcmp(e2, "off") != 0))
            _snprintf_s(why, sizeof why, _TRUNCATE, "check ohne Dienst: '%s'", e2);
    }
    ST_RESULT("W487 account: gamertag rule (edge cases), create/gamertag_check bodies with JSON escaping, status/gamertag_check/gamertag_set parsers incl. gamertag_refused/change_limit, local refusal without network");
#undef ST_RESULT
    wipe(K, sizeof K);
    wipe(G, sizeof G);
}
