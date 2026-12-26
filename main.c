#include <tamtypes.h>
#include <kernel.h>
#include <sifrpc.h>
#include <loadfile.h>
#include <libpad.h>
#include <gsKit.h>
#include <dmaKit.h>
#include <math.h>
#include <string.h>
#include <stdio.h>

#define RGB(r,g,b) GS_SETREG_RGBAQ((r),(g),(b),0x80,0)
#define EYE 1.6f
#define FOC 400.0f
#define NTREE 90
#define NHOUSE 6

enum { TITULO, INTRO, JOGO, NOTA, PAUSA, MORTE, FIM };

static char padBuf[256] __attribute__((aligned(64)));
static GSGLOBAL *gs;
static float px, pz, yaw, sy_, cy_, mx, mz, bat, folego;
static int lanterna, paginas, pegou[5], estado, tela, frame;

/* ---------- FONTE 3x5 ---------- */
static const u16 AZ[26] = {
 025755,065656,034443,065556,074647,074644,034553,055755,072227,011152,055655,044447,057755,
 065555,025552,065644,025563,065655,034216,072222,055557,055552,055775,055255,055222,071247};
static const u16 NUM[10] = {075557,026227,071747,071717,055711,074717,074757,071111,075757,075717};

static void texto(float x, float y, float s, u64 cor, const char *t) {
    float ox = x;
    for (; *t; t++) {
        char c = *t; u16 g = 0; int i;
        if (c == '\n') { x = ox; y += s * 7; continue; }
        if (c >= 'A' && c <= 'Z') g = AZ[c - 'A'];
        else if (c >= '0' && c <= '9') g = NUM[c - '0'];
        else if (c == '.') g = 000002; else if (c == ',') g = 000024;
        else if (c == '!') g = 022202; else if (c == '?') g = 061202;
        else if (c == ':') g = 002020; else if (c == '-') g = 000700;
        else if (c == '/') g = 011244;
        for (i = 0; i < 15; i++)
            if (g & (1 << (14 - i))) {
                float a = x + (i % 3) * s, b = y + (i / 3) * s;
                gsKit_prim_sprite(gs, a, b, a + s, b + s, 1, cor);
            }
        x += s * 4;
    }
}

/* ---------- HISTORIA ---------- */
static const char *intro[3] = {
 "VILA SERENA, 1998.\n\nHA VINTE ANOS O SINO DA CAPELA\nTOCOU A MEIA-NOITE, SEM NINGUEM\nPUXAR A CORDA. DE MANHA, AS CASAS\nESTAVAM VAZIAS. PRATOS NA MESA,\nPORTAS ABERTAS. NINGUEM VOLTOU.",
 "VOCE E CHARLIE.\n\nSUA IRMA LIA, REPORTER, FOI ATE A\nVILA INVESTIGAR. TRES DIAS DEPOIS\nCHEGOU UMA FITA COM A VOZ DELA:\n\n- CHARLIE, NAO DEIXE ELE TE VER\nNO ESCURO.",
 "VOCE CHEGOU A NOITE. O CARRO\nMORREU NA ESTRADA.\n\nACHE AS 5 PAGINAS DO DIARIO DE LIA.\nA LUZ DA LANTERNA SEGURA O VIGIA,\nMAS A BATERIA ACABA."};
static const char *notas[5] = {
 "PAGINA 1\n\nOS MORADORES NAO FUGIRAM. ACHEI\nSAPATOS ENFILEIRADOS NA ESTRADA,\nTODOS APONTANDO PARA A CAPELA.",
 "PAGINA 2\n\nO PADRE AMARO FUNDIU O SINO COM\nMETAL TIRADO DE UM POCO ANTIGO.\nNA PRIMEIRA BADALADA, ALGO\nRESPONDEU LA DE BAIXO.",
 "PAGINA 3\n\nCHAMAM DE VIGIA. NAO TEM ROSTO,\nSO DOIS OLHOS BRANCOS. ELE ANDA\nQUANDO NINGUEM ILUMINA.",
 "PAGINA 4\n\nELE COPIA VOZES. SE OUVIR MINHA\nVOZ TE CHAMANDO NA MATA, CHARLIE,\nNAO SOU EU.",
 "PAGINA 5\n\nESTOU VIVA, ESCONDIDA SOB O ALTAR.\nO SINO O TROUXE, O SINO O LEVA.\nVA ATE A CAPELA, AO NORTE, E\nTOQUE ANTES QUE ELE CHEGUE."};

/* ---------- MUNDO ---------- */
static float tx[NTREE], tz[NTREE];
static const float hx[NHOUSE] = {-18, 16,-25, 22,-8, 0};
static const float hz[NHOUSE] = { -8, -4, 15, 18, 6, 32};  /* ultima = capela */
static const float gx[5] = {-18, 22, 30,-30, -5};
static const float gz[5] = { -3, 23,-25, 28,-30};

static void novo_jogo(void) {
    unsigned s = 12345; int i;
    for (i = 0; i < NTREE; i++) {
        s = s * 1103515245 + 12345; tx[i] = (float)((s >> 8) % 76) - 38;
        s = s * 1103515245 + 12345; tz[i] = (float)((s >> 8) % 76) - 38;
        if (fabsf(tx[i]) < 6 && fabsf(tz[i]) < 40) tx[i] += 12; /* estrada */
    }
    px = 0; pz = -36; yaw = 0; mx = 25; mz = 30;
    bat = 100; folego = 100; lanterna = 1; paginas = 0; tela = 0;
    memset(pegou, 0, sizeof(pegou));
}

static int livre(float x, float z) {
    int i;
    if (fabsf(x) > 38 || fabsf(z) > 38) return 0;
    for (i = 0; i < NHOUSE; i++)
        if (fabsf(x - hx[i]) < 3.5f && fabsf(z - hz[i]) < 3.5f) return 0;
    return 1;
}

/* ---------- RENDER 3D ---------- */
typedef struct { float x, y, z; } V;

/* distancia ate cada plano de recorte (espaco da camera) */
static float plano(V v, int p) {
    switch (p) {
        case 0: return v.z - 0.3f;
        case 1: return 1.2f * v.z + v.x;
        case 2: return 1.2f * v.z - v.x;
        case 3: return 1.0f * v.z + v.y;
        default: return 1.0f * v.z - v.y;
    }
}

/* cor com neblina e lanterna */
static u64 luz(int r, int g, int b, float d) {
    float alcance = lanterna ? 24.0f : 10.0f;
    float k = 1.0f - d / alcance;
    if (k < 0.08f) k = 0.08f;
    return RGB((int)(r * k), (int)(g * k), (int)(b * k));
}

static void poli(const V *w, int n, u64 cor) {
    V a[12], b[12]; int i, p, m;
    for (i = 0; i < n; i++) {
        float dx = w[i].x - px, dz = w[i].z - pz;
        a[i].x = dx * cy_ - dz * sy_;
        a[i].y = w[i].y - EYE;
        a[i].z = dx * sy_ + dz * cy_;
    }
    for (p = 0; p < 5; p++) {
        for (i = 0, m = 0; i < n; i++) {
            V u = a[i], v = a[(i + 1) % n];
            float du = plano(u, p), dv = plano(v, p);
            if (du >= 0) b[m++] = u;
            if ((du >= 0) != (dv >= 0)) {
                float t = du / (du - dv);
                b[m].x = u.x + (v.x - u.x) * t;
                b[m].y = u.y + (v.y - u.y) * t;
                b[m].z = u.z + (v.z - u.z) * t;
                m++;
            }
        }
        n = m; if (n < 3) return;
        memcpy(a, b, n * sizeof(V));
    }
    for (i = 0; i < n; i++) {
        a[i].x = 320 + a[i].x * FOC / a[i].z;
        a[i].y = 224 - a[i].y * FOC / a[i].z;
    }
    for (i = 1; i < n - 1; i++)
        gsKit_prim_triangle(gs, a[0].x, a[0].y, a[i].x, a[i].y, a[i+1].x, a[i+1].y, 1, cor);
}

/* retangulo sempre virado para a camera; lado = deslocamento lateral */
static void placa(float x, float z, float lado, float w, float y0, float y1, u64 cor) {
    float ax = x + cy_ * (lado - w), az = z - sy_ * (lado - w);
    float bx = x + cy_ * (lado + w), bz = z - sy_ * (lado + w);
    V q[4] = {{ax,y0,az},{bx,y0,bz},{bx,y1,bz},{ax,y1,az}};
    poli(q, 4, cor);
}

static void parede(float x0, float z0, float x1, float z1, float h, u64 cor) {
    V q[4] = {{x0,0,z0},{x1,0,z1},{x1,h,z1},{x0,h,z0}};
    poli(q, 4, cor);
}

static void casa(int i, float d) {
    float a = hx[i]-3, b = hx[i]+3, c = hz[i]-3, e = hz[i]+3;
    int cap = (i == NHOUSE-1);
    float h = cap ? 6 : 3.5f;
    u64 c1 = cap ? luz(200,200,210,d) : luz(150,100,70,d);
    u64 c2 = cap ? luz(150,150,165,d) : luz(110,70,50,d);
    if (pz < c) { parede(a,c,b,c,h,c1); parede(hx[i]-0.8f,c-.02f,hx[i]+0.8f,c-.02f,2.4f,luz(30,15,10,d)); }
    if (pz > e) parede(a,e,b,e,h,c1);
    if (px < a) parede(a,c,a,e,h,c2);
    if (px > b) parede(b,c,b,e,h,c2);
    if (cap) { placa(hx[i],hz[i],0,0.2f,h,h+2.5f,luz(220,200,90,d));
               placa(hx[i],hz[i],0,0.8f,h+1.4f,h+1.8f,luz(220,200,90,d)); }
}

static void mundo(void) {
    static struct { float d, x, z; int tipo, id; } o[NTREE+NHOUSE+8], t;
    int n = 0, i, j;
    float x, z, bx = floorf(px/4)*4, bz = floorf(pz/4)*4;
    sy_ = sinf(yaw); cy_ = cosf(yaw);

    gsKit_prim_sprite(gs, 0, 0, 640, 224, 1, RGB(6,8,20));
    gsKit_prim_sprite(gs, 0, 224, 640, 448, 1, RGB(3,8,3));
    for (z = bz-24; z < bz+24; z += 4)
        for (x = bx-24; x < bx+24; x += 4) {
            float d = hypotf(x+2-px, z+2-pz);
            int par = ((int)(x+z)/4) & 1;
            V q[4] = {{x,0,z},{x+4,0,z},{x+4,0,z+4},{x,0,z+4}};
            if (fabsf(x+2) < 3) poli(q, 4, luz(110+par*10, 90, 65, d));
            else poli(q, 4, luz(30, 80+par*20, 30, d));
        }

#define ADD(X,Z,T,I) { o[n].x=X; o[n].z=Z; o[n].tipo=T; o[n].id=I; \
    o[n].d=hypotf((X)-px,(Z)-pz); if (o[n].d < 28 || T == 3) n++; }
    for (i = 0; i < NTREE; i++) ADD(tx[i], tz[i], 0, i)
    for (i = 0; i < NHOUSE; i++) ADD(hx[i], hz[i], 1, i)
    for (i = 0; i < 5; i++) if (!pegou[i]) ADD(gx[i], gz[i], 2, i)
    ADD(mx, mz, 3, 0)

    for (i = 1; i < n; i++) {          /* longe primeiro */
        t = o[i];
        for (j = i-1; j >= 0 && o[j].d < t.d; j--) o[j+1] = o[j];
        o[j+1] = t;
    }
    for (i = 0; i < n; i++) {
        float d = o[i].d; x = o[i].x; z = o[i].z;
        if (o[i].tipo == 0) {
            V f[3] = {{x-cy_*1.6f,1.5f,z+sy_*1.6f},{x+cy_*1.6f,1.5f,z-sy_*1.6f},{x,5,z}};
            placa(x, z, 0, 0.25f, 0, 1.8f, luz(90,60,35,d));
            poli(f, 3, luz(20,90,40,d));
        } else if (o[i].tipo == 1) casa(o[i].id, d);
        else if (o[i].tipo == 2) {
            float s = 0.15f * sinf(frame * 0.08f);
            placa(x, z, 0, 0.3f, 0.7f+s, 1.5f+s, RGB(240,230,170)); /* brilha */
        } else {
            u64 corpo = luz(25,15,30,d);
            placa(x,z,-0.25f,0.12f,0,1.1f,corpo);
            placa(x,z, 0.25f,0.12f,0,1.1f,corpo);
            placa(x,z,0,0.45f,1.0f,2.4f,corpo);
            placa(x,z,-0.65f,0.09f,0.5f,2.2f,corpo);
            placa(x,z, 0.65f,0.09f,0.5f,2.2f,corpo);
            placa(x,z,0,0.3f,2.4f,3.0f,corpo);
            placa(x,z,-0.12f,0.05f,2.7f,2.8f,RGB(255,255,255));
            placa(x,z, 0.12f,0.05f,2.7f,2.8f,RGB(255,255,255));
        }
    }
}

/* ---------- CONTROLE ---------- */
static void espera_pad(void) {
    int s;
    do { s = padGetState(0,0); }
    while (s != PAD_STATE_STABLE && s != PAD_STATE_FINDCTP1 && s != PAD_STATE_DISCONN);
}

static void atualiza(int pad, int novo, int jx, int jy) {
    float frente = 0, giro = 0, vel = 0.07f, dx, dz, d, nx, nz;
    int i;
    if (pad & PAD_UP) frente = 1;
    if (pad & PAD_DOWN) frente = -1;
    if (pad & PAD_LEFT) giro = -1;
    if (pad & PAD_RIGHT) giro = 1;
    if (jy < -40) frente = 1; else if (jy > 40) frente = -1;
    if (jx < -40) giro = -1; else if (jx > 40) giro = 1;
    if ((pad & PAD_R1) && folego > 1 && frente > 0) { vel = 0.14f; folego -= 0.6f; }
    else if (folego < 100) folego += 0.25f;
    yaw += giro * 0.04f;
    nx = px + sinf(yaw)*frente*vel; nz = pz + cosf(yaw)*frente*vel;
    if (livre(nx, pz)) px = nx;
    if (livre(px, nz)) pz = nz;

    if (novo & PAD_SQUARE) lanterna = !lanterna;
    if (lanterna) bat -= 0.025f; else bat += 0.04f;
    if (bat > 100) bat = 100;
    if (bat <= 0) { bat = 0; lanterna = 0; }

    /* o Vigia: para quando iluminado */
    dx = px - mx; dz = pz - mz; d = hypotf(dx, dz);
    i = lanterna && d < 18 && (-dx*sinf(yaw) - dz*cosf(yaw)) / (d+0.01f) > 0.85f;
    if (!i && d > 0.1f) {
        float v = 0.028f + paginas * 0.008f;
        mx += dx/d*v; mz += dz/d*v;
    }
    if (d < 1.2f) estado = MORTE;

    for (i = 0; i < 5; i++)
        if (!pegou[i] && hypotf(gx[i]-px, gz[i]-pz) < 1.5f) {
            pegou[i] = 1; tela = paginas++; estado = NOTA;
            mx = -px; mz = -pz;  /* reaparece longe */
            if (hypotf(mx-px, mz-pz) < 20) { mx = px > 0 ? -35 : 35; mz = 35; }
        }
    /* sino: na frente da capela */
    if (paginas == 5 && (novo & PAD_CROSS) && hypotf(hx[5]-px, hz[5]-3-pz) < 3) estado = FIM;
}

static void hud(void) {
    char b[48]; int i; float d = hypotf(mx-px, mz-pz);
    float alvo_x = 0, alvo_z = 29, melhor = 999, ang;
    for (i = 0; i < 5; i++) {
        float k = hypotf(gx[i]-px, gz[i]-pz);
        if (!pegou[i] && k < melhor) { melhor = k; alvo_x = gx[i]; alvo_z = gz[i]; }
    }
    sprintf(b, "PAGINAS %d/5", paginas);
    texto(40, 30, 4, RGB(220,220,220), b);
    gsKit_prim_sprite(gs, 40, 60, 40 + bat*1.5f, 68, 1, RGB(230,200,40));
    gsKit_prim_sprite(gs, 40, 74, 40 + folego*1.5f, 80, 1, RGB(60,160,220));
    ang = atan2f(alvo_x-px, alvo_z-pz) - yaw;
    while (ang > 3.1416f) ang -= 6.2832f;
    while (ang < -3.1416f) ang += 6.2832f;
    texto(440, 30, 3, RGB(180,180,120),
          fabsf(ang) < 0.3f ? "EM FRENTE" : fabsf(ang) > 2.6f ? "ATRAS" : ang > 0 ? "DIREITA -" : "- ESQUERDA");
    if (d < 12 && (frame % (int)(10 + d*3)) < 8)   /* batimento */
    {
        gsKit_prim_sprite(gs, 0, 0, 640, 12, 1, RGB(150,0,0));
        gsKit_prim_sprite(gs, 0, 436, 640, 448, 1, RGB(150,0,0));
    }
    if (paginas == 5) texto(120, 400, 3, RGB(255,220,100), "VA A CAPELA E APERTE X NA PORTA");
}

int main(void) {
    struct padButtonStatus btn;
    int old = 0;
    SifInitRpc(0);
    SifLoadModule("rom0:SIO2MAN", 0, NULL);
    SifLoadModule("rom0:PADMAN", 0, NULL);
    padInit(0); padPortOpen(0, 0, padBuf);
    espera_pad();
    padSetMainMode(0, 0, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
    espera_pad();

    gs = gsKit_init_global_custom(GS_RENDER_QUEUE_OS_POOLSIZE * 4, GS_RENDER_QUEUE_PER_POOLSIZE);
    gs->Mode = GS_MODE_NTSC; gs->Width = 640; gs->Height = 448;
    gs->ZBuffering = GS_SETTING_OFF;
    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC,
                D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);
    gsKit_set_test(gs, GS_ZTEST_OFF);
    novo_jogo();
    estado = TITULO;

    while (1) {
        int pad = 0, novo, jx = 0, jy = 0;
        if (padRead(0, 0, &btn)) {
            pad = 0xffff ^ btn.btns;
            if ((btn.mode >> 4) == 7) { jx = btn.ljoy_h - 128; jy = btn.ljoy_v - 128; }
        }
        novo = pad & ~old; old = pad; frame++;
        gsKit_clear(gs, RGB(0,0,0));

        switch (estado) {
        case TITULO:
            texto(104, 90, 9, RGB(180,0,0), "VILA SERENA");
            texto(176, 180, 4, RGB(200,200,200), "O SINO DA MEIA-NOITE");
            if (frame % 60 < 40) texto(176, 290, 5, RGB(255,255,255), "START - JOGAR");
            texto(80, 380, 3, RGB(130,130,130), "ANALOGICO ANDA   R1 CORRE\nQUADRADO LANTERNA   START PAUSA");
            if (novo & (PAD_START | PAD_CROSS)) { novo_jogo(); estado = INTRO; }
            break;
        case INTRO:
            texto(40, 80, 4, RGB(210,210,210), intro[tela]);
            texto(440, 400, 3, RGB(255,220,100), "X CONTINUAR");
            if ((novo & PAD_CROSS) && ++tela == 3) estado = JOGO;
            break;
        case NOTA:
            texto(40, 100, 4, RGB(230,220,180), notas[tela]);
            texto(440, 400, 3, RGB(255,220,100), "X FECHAR");
            if (novo & PAD_CROSS) estado = JOGO;
            break;
        case JOGO:
            atualiza(pad, novo, jx, jy);
            mundo(); hud();
            if ((novo & PAD_START) && estado == JOGO) estado = PAUSA;
            break;
        case PAUSA:
            texto(248, 200, 6, RGB(255,255,255), "PAUSA");
            if (novo & PAD_START) estado = JOGO;
            break;
        case MORTE:
            texto(128, 150, 8, RGB(200,0,0), "ELE TE VIU");
            texto(176, 300, 4, RGB(200,200,200), "START - MENU");
            if (novo & PAD_START) estado = TITULO;
            break;
        case FIM:
            texto(40, 90, 4, RGB(230,230,230),
              "O SINO TOCA. O VIGIA GRITA E AFUNDA\nDE VOLTA NA TERRA.\n\nLIA SAI DE BAIXO DO ALTAR. VOCES\nCORREM ATE O AMANHECER.\n\nNO RADIO DO CARRO, UMA VOZ CHAMA:\n- CHARLIE... VOCE ME DEIXOU AI.\n\nQUEM ESTA NO BANCO AO LADO?");
            texto(248, 380, 4, RGB(180,0,0), "FIM");
            if (novo & PAD_START) estado = TITULO;
            break;
        }
        gsKit_queue_exec(gs);
        gsKit_sync_flip(gs);
    }
    return 0;
}
