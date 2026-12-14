// 10-Pin Bowling - OpenGL / GLUT (2D top view + 3D bonus)
#include <cstdio>
#include <cstdlib>
#include <cmath>
#include <GL/glut.h>

const float PI = 3.14159265f, DT = 1.0f / 60.0f;
const float BALL_R = 0.24f, PIN_R = 0.14f, LANE_END = 10.8f, GUTTER = 0.45f;
const int W = 900, H = 800;

struct Pin { float x, z, vx, vz, fall, spin, dx, dz; bool active, down; };
enum State { AIM, ROLL, SETTLE, OVER };

Pin pins[10];
State state;
float ballX, ballZ, ballVX, ballVZ, aimDeg, hook, timer, ballSpin;
int power = 60, mode = 1, frame, cnt[10], fr[10][3], rolls[25], nRolls, standBefore;
int strikes, spares, gutters, best[2] = {0, 0};
bool gutter, paused, view3D = false, newBest;
char msg[64] = "";

// Mode 1: normal lane.  Mode 2: narrower lane with a side slope.
float halfW() { return mode == 1 ? 1.3f : 1.05f; }
float slope() { return mode == 1 ? 0.0f : 0.25f; }

// ---------------- game logic ----------------
void resetPins() {
    int i = 0;
    for (int row = 0; row < 4; row++)
        for (int k = 0; k <= row; k++, i++) {
            Pin p = {(k - row / 2.0f) * 0.55f, 8.5f + row * 0.5f, 0, 0, 0, 0, 0, 1, true, false};
            pins[i] = p;
        }
}
void resetBall() {
    ballX = 0; ballZ = 0.3f; ballVX = ballVZ = 0;
    aimDeg = 0; hook = 0; ballSpin = 0; gutter = false; state = AIM;
}
void newGame() {
    for (int i = 0; i < 10; i++) cnt[i] = 0;
    frame = nRolls = strikes = spares = gutters = 0;
    paused = newBest = false; msg[0] = 0;
    resetPins(); resetBall();
}
int standing() {
    int n = 0;
    for (int i = 0; i < 10; i++) if (pins[i].active && !pins[i].down) n++;
    return n;
}
// Real bowling scoring. cum[f] = running total, or -1 if the bonus is not known yet.
int computeScore(int cum[10]) {
    int i = 0, total = 0;
    for (int f = 0; f < 10; f++) cum[f] = -1;
    for (int f = 0; f < 9; f++) {
        if (i >= nRolls) return total;
        if (rolls[i] == 10) {                       // strike: 10 + next two rolls
            if (i + 2 >= nRolls) return total;
            total += 10 + rolls[i + 1] + rolls[i + 2]; i += 1;
        } else {
            if (i + 1 >= nRolls) return total;
            int s = rolls[i] + rolls[i + 1];
            if (s == 10) {                          // spare: 10 + next roll
                if (i + 2 >= nRolls) return total;
                total += 10 + rolls[i + 2];
            } else total += s;
            i += 2;
        }
        cum[f] = total;
    }
    if (cnt[9] == 3 || (cnt[9] == 2 && fr[9][0] + fr[9][1] < 10)) {  // 10th frame
        for (int j = 0; j < cnt[9]; j++) total += fr[9][j];
        cum[9] = total;
    }
    return total;
}
void loadBest() {
    FILE *f = fopen("bowling_best.txt", "r");
    if (f) { if (fscanf(f, "%d %d", &best[0], &best[1]) != 2) best[0] = best[1] = 0; fclose(f); }
}
void saveBest() {
    FILE *f = fopen("bowling_best.txt", "w");
    if (f) { fprintf(f, "%d %d", best[0], best[1]); fclose(f); }
}
void endRoll() {
    int k = standBefore - standing();
    bool fresh = (standBefore == 10);
    fr[frame][cnt[frame]++] = k;
    rolls[nRolls++] = k;
    if (k == 10 && fresh) strikes++;
    else if (k == standBefore && k > 0) spares++;
    if (gutter) gutters++;

    bool nextFrame = false, over = false;
    if (frame < 9) nextFrame = (standing() == 0 || cnt[frame] == 2);
    else over = cnt[9] == 3 || (cnt[9] == 2 && fr[9][0] + fr[9][1] < 10);

    if (over) {
        int cum[10], s = computeScore(cum);
        if (s > best[mode - 1]) { best[mode - 1] = s; newBest = true; saveBest(); }
        state = OVER; return;
    }
    if (nextFrame) { frame++; resetPins(); }
    else if (standing() == 0) resetPins();          // bonus rack in the 10th frame
    else for (int i = 0; i < 10; i++) if (pins[i].down) pins[i].active = false;
    msg[0] = 0; resetBall();
}
// Circle-circle collision with impulse. Returns true on a hit.
bool collide(float ax, float az, float &avx, float &avz, float ma,
             Pin &b, float minDist) {
    float nx = b.x - ax, nz = b.z - az, d = sqrtf(nx * nx + nz * nz);
    if (d >= minDist || d < 0.0001f) return false;
    nx /= d; nz /= d;
    float rel = (avx - b.vx) * nx + (avz - b.vz) * nz;
    if (rel <= 0) return false;                     // already moving apart
    float j = 1.8f * rel / (1.0f / ma + 1.0f);      // restitution 0.8, pin mass 1
    avx -= j / ma * nx; avz -= j / ma * nz;
    b.vx += j * nx; b.vz += j * nz;
    b.down = true;
    return true;
}
void physics(float dt) {
    if (!gutter) {
        ballVX += (hook * 1.2f + slope()) * dt;     // hook + lane slope
        if (fabs(ballX + ballVX * dt) > halfW()) gutter = true;
    }
    if (gutter) { ballX = (ballX < 0 ? -1 : 1) * (halfW() + GUTTER / 2); ballVX = 0; }
    ballX += ballVX * dt; ballZ += ballVZ * dt;
    ballSpin += ballVZ * dt / BALL_R * 57.3f;

    bool ballOnLane = !gutter && ballZ < LANE_END;
    for (int i = 0; i < 10; i++) {
        Pin &p = pins[i];
        if (!p.active) continue;
        if (ballOnLane) collide(ballX, ballZ, ballVX, ballVZ, 4.0f, p, BALL_R + PIN_R);
        float sp = sqrtf(p.vx * p.vx + p.vz * p.vz);
        if (sp > 0.05f) {
            p.dx = p.vx / sp; p.dz = p.vz / sp;
            for (int j = 0; j < 10; j++)            // pin-pin (a falling pin reaches farther)
                if (j != i && pins[j].active && !pins[j].down)
                    collide(p.x, p.z, p.vx, p.vz, 1.0f, pins[j], PIN_R * 2 + 0.12f);
            p.x += p.vx * dt; p.z += p.vz * dt;
            p.spin += sp * 120 * dt;
            p.vx *= 1 - 2.0f * dt; p.vz *= 1 - 2.0f * dt;
            if (fabs(p.x) > halfW() + GUTTER) p.vx = -p.vx * 0.5f;
            if (p.z > LANE_END + 0.3f) p.vz = -fabs(p.vz) * 0.4f;
        } else p.vx = p.vz = 0;
        if (p.down && p.fall < 90) p.fall += 300 * dt;
    }
}
void update(int) {
    if (!paused) {
        if (state == ROLL) {
            for (int s = 0; s < 4; s++) physics(DT / 4);
            timer += DT;
            bool moving = false;
            for (int i = 0; i < 10; i++)
                if (pins[i].active && (pins[i].vx != 0 || pins[i].vz != 0)) moving = true;
            if ((ballZ > LANE_END + 0.5f && !moving) || timer > 8) {
                int k = standBefore - standing();
                if (k == 10) sprintf(msg, "STRIKE!");
                else if (k == standBefore && k > 0) sprintf(msg, "SPARE!");
                else if (gutter && k == 0) sprintf(msg, "GUTTER BALL");
                else sprintf(msg, "%d PINS", k);
                state = SETTLE; timer = 0;
            }
        } else if (state == SETTLE) {
            timer += DT;
            if (timer > 1.5f) endRoll();
        }
    }
    glutPostRedisplay();
    glutTimerFunc(16, update, 0);
}

// ---------------- drawing ----------------
void rect(float x1, float y1, float x2, float y2) { glRectf(x1, y1, x2, y2); }
void ellipse(float x, float y, float rx, float ry) {
    glBegin(GL_POLYGON);
    for (int i = 0; i < 24; i++) glVertex2f(x + rx * cos(i * PI / 12), y + ry * sin(i * PI / 12));
    glEnd();
}
void text(float x, float y, const char *s, void *font = GLUT_BITMAP_HELVETICA_18) {
    glRasterPos2f(x, y);
    while (*s) glutBitmapCharacter(font, *s++);
}
void ortho() {
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluOrtho2D(0, W, 0, H);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    glDisable(GL_DEPTH_TEST); glDisable(GL_LIGHTING);
}
void drawAim() {
    float a = aimDeg * PI / 180, ex = ballX + sin(a) * 2.2f, ez = ballZ + cos(a) * 2.2f;
    glColor3f(1, 0.2f, 0.2f); glLineWidth(3);
    glBegin(GL_LINES);
    if (view3D) {
        glVertex3f(ballX, 0.05f, -ballZ); glVertex3f(ex, 0.05f, -ez);
    } else {
        glVertex2f(ballX, ballZ); glVertex2f(ex, ez);
        glVertex2f(ex, ez); glVertex2f(ex - sin(a + 0.5f) * 0.3f, ez - cos(a + 0.5f) * 0.3f);
        glVertex2f(ex, ez); glVertex2f(ex - sin(a - 0.5f) * 0.3f, ez - cos(a - 0.5f) * 0.3f);
    }
    glEnd(); glLineWidth(1);
}
void draw2D() {
    ortho();
    glPushMatrix();
    glTranslatef(W / 2, 50, 0); glScalef(56, 56, 1);
    float h = halfW();
    glColor3f(0.25f, 0.25f, 0.28f); rect(-h - GUTTER, 0, h + GUTTER, LANE_END);  // gutters
    glColor3f(0.82f, 0.62f, 0.36f); rect(-h, 0, h, LANE_END);                    // wood
    glColor3f(0.65f, 0.45f, 0.25f);
    glBegin(GL_LINES);
    for (float x = -h; x <= h; x += h / 6) { glVertex2f(x, 0); glVertex2f(x, LANE_END); }
    glEnd();
    for (int i = 0; i < 10; i++) {
        Pin &p = pins[i];
        if (!p.active) continue;
        float t = p.fall / 90;
        glPushMatrix();
        glTranslatef(p.x, p.z, 0);
        if (p.down) glRotatef(atan2(p.dz, p.dx) * 57.3f + p.spin, 0, 0, 1);
        if (p.down) glColor3f(0.75f, 0.75f, 0.75f); else glColor3f(1, 1, 1);
        ellipse(t * 0.12f, 0, PIN_R + t * 0.14f, PIN_R - t * 0.04f);
        glColor3f(0.85f, 0.1f, 0.1f); ellipse(t * 0.25f, 0, 0.05f, 0.07f);
        glPopMatrix();
    }
    if (ballZ < LANE_END + 0.3f) {
        glColor3f(0.08f, 0.08f, 0.2f); ellipse(ballX, ballZ, BALL_R, BALL_R);
        glColor3f(0.5f, 0.5f, 0.8f); ellipse(ballX - 0.08f, ballZ + 0.08f, 0.05f, 0.05f);
    }
    if (state == AIM) drawAim();
    glPopMatrix();
}
void box3D(float x, float y, float z, float sx, float sy, float sz) {
    glPushMatrix(); glTranslatef(x, y, z); glScalef(sx, sy, sz); glutSolidCube(1); glPopMatrix();
}
void sphere3D(float y, float r, float sy) {
    glPushMatrix(); glTranslatef(0, y, 0); glScalef(1, sy, 1); glutSolidSphere(r, 16, 16); glPopMatrix();
}
void draw3D() {
    glMatrixMode(GL_PROJECTION); glLoadIdentity(); gluPerspective(50, (double)W / H, 0.1, 100);
    glMatrixMode(GL_MODELVIEW); glLoadIdentity();
    float cz = ballZ > 6.5f ? 6.5f : ballZ;           // camera follows the ball
    gluLookAt(ballX * 0.4f, 1.9, -(cz - 2.8f),  ballX * 0.2f, 0, -(cz + 3.0f),  0, 1, 0);
    glEnable(GL_DEPTH_TEST); glEnable(GL_LIGHTING); glEnable(GL_LIGHT0);
    glEnable(GL_COLOR_MATERIAL); glEnable(GL_NORMALIZE);
    float light[] = {1, 3, 2, 0};
    glLightfv(GL_LIGHT0, GL_POSITION, light);

    float h = halfW();
    glColor3f(0.82f, 0.62f, 0.36f); box3D(0, -0.1f, -LANE_END / 2, 2 * h, 0.2f, LANE_END);
    for (int s = -1; s <= 1; s += 2) {
        glColor3f(0.2f, 0.2f, 0.22f);
        box3D(s * (h + GUTTER / 2), -0.3f, -LANE_END / 2, GUTTER, 0.1f, LANE_END);
        glColor3f(0.1f, 0.25f, 0.5f);
        box3D(s * (h + GUTTER + 0.1f), -0.1f, -LANE_END / 2, 0.2f, 0.4f, LANE_END);
    }
    for (int i = 0; i < 10; i++) {
        Pin &p = pins[i];
        if (!p.active) continue;
        glPushMatrix();
        glTranslatef(p.x, p.fall / 90 * PIN_R, -p.z);
        glRotatef(p.fall, -p.dz, 0, -p.dx);            // tip over in the hit direction
        glRotatef(p.spin, 0, 1, 0);
        glColor3f(1, 1, 1);
        sphere3D(0.25f, PIN_R, 1.8f);                  // body
        sphere3D(0.57f, 0.08f, 1.2f);                  // head
        glColor3f(0.9f, 0.1f, 0.1f); sphere3D(0.46f, 0.075f, 0.6f);
        glPopMatrix();
    }
    if (ballZ < LANE_END + 0.3f) {
        glPushMatrix();
        glTranslatef(ballX, gutter ? 0 : BALL_R, -ballZ);
        glRotatef(-ballSpin, 1, 0, 0);
        glColor3f(0.1f, 0.1f, 0.35f); glutSolidSphere(BALL_R, 24, 24);
        glColor3f(0.8f, 0.8f, 0.9f); glTranslatef(0, BALL_R * 0.95f, 0); glutSolidSphere(0.04f, 8, 8);
        glPopMatrix();
    }
    glDisable(GL_LIGHTING);
    if (state == AIM) drawAim();
}
void drawScoreboard() {
    int cum[10];
    computeScore(cum);
    char s[16];
    for (int f = 0; f < 10; f++) {
        float x = 30 + f * 84;
        if (f == frame && state != OVER) glColor3f(0.3f, 0.3f, 0.55f); else glColor3f(0.15f, 0.15f, 0.2f);
        rect(x, 695, x + 82, 790);
        glColor3f(1, 1, 0.4f); sprintf(s, "%d", f + 1); text(x + 35, 772, s);
        glColor3f(1, 1, 1);
        int left = 10; bool fresh = true;
        for (int j = 0; j < cnt[f]; j++) {
            int v = fr[f][j];
            if (v == left) { sprintf(s, "%s", fresh ? "X" : "/"); left = 10; fresh = true; }
            else { if (v) sprintf(s, "%d", v); else sprintf(s, "-"); left -= v; fresh = false; }
            text(x + 12 + j * 26, 740, s);
        }
        if (cum[f] >= 0) { sprintf(s, "%d", cum[f]); text(x + 28, 706, s); }
    }
}
void drawHUD() {
    ortho();
    drawScoreboard();
    char s[128];
    int cum[10], score = computeScore(cum);
    glColor3f(1, 1, 1);
    sprintf(s, "Frame: %d/10", frame + 1); text(20, 660, s);
    sprintf(s, "Roll: %d", state == OVER ? cnt[9] : cnt[frame] + 1); text(20, 635, s);
    sprintf(s, "Score: %d", score); text(20, 610, s);
    sprintf(s, "Best: %d", best[mode - 1]); text(20, 585, s);
    sprintf(s, "Mode %d: %s", mode, mode == 1 ? "Classic" : "Narrow + slope >>"); text(20, 560, s);
    sprintf(s, "Hook: %+.1f", hook); text(20, 535, s);
    sprintf(s, "Angle: %.0f", aimDeg); text(20, 510, s);
    const char *help[] = {"Left/Right: move", "Q/E: aim", "Up/Down: power", "Space: roll",
                          "A/D: hook", "V: 2D/3D", "1/2: mode", "P: pause  R: restart"};
    for (int i = 0; i < 8; i++) text(20, 250 - i * 24, help[i]);
    // power bar
    glColor3f(0.2f, 0.2f, 0.2f); rect(830, 100, 865, 500);
    glColor3f(power / 100.0f, 1 - power / 120.0f, 0.1f); rect(830, 100, 865, 100 + power * 4);
    glColor3f(1, 1, 1); sprintf(s, "%d%%", power); text(828, 515, s); text(820, 75, "POWER");

    if (state == SETTLE) { glColor3f(1, 1, 0); text(410, 400, msg, GLUT_BITMAP_TIMES_ROMAN_24); }
    if (paused) { glColor3f(1, 1, 0); text(410, 420, "PAUSED", GLUT_BITMAP_TIMES_ROMAN_24); }
    if (state == OVER) {
        glColor3f(0.05f, 0.05f, 0.1f); rect(250, 250, 650, 560);
        glColor3f(1, 1, 0); text(380, 520, score >= 100 ? "YOU WIN!" : "GAME OVER", GLUT_BITMAP_TIMES_ROMAN_24);
        glColor3f(1, 1, 1);
        sprintf(s, "Final score: %d", score); text(370, 470, s);
        sprintf(s, "Strikes: %d", strikes); text(370, 440, s);
        sprintf(s, "Spares: %d", spares); text(370, 410, s);
        sprintf(s, "Gutter balls: %d", gutters); text(370, 380, s);
        sprintf(s, "Best score: %d %s", best[mode - 1], newBest ? "(NEW!)" : ""); text(370, 350, s);
        text(345, 290, "Press R to play again");
    }
}
void display() {
    glClearColor(0.07f, 0.09f, 0.13f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    if (view3D) draw3D(); else draw2D();
    drawHUD();
    glutSwapBuffers();
}
void reshape(int w, int h) {                          // keep aspect ratio
    int vw = w, vh = w * H / W;
    if (vh > h) { vh = h; vw = h * W / H; }
    glViewport((w - vw) / 2, (h - vh) / 2, vw, vh);
}

// ---------------- input ----------------
void keyboard(unsigned char k, int, int) {
    if (k == 27) exit(0);
    if (k == 'r' || k == 'R') newGame();
    if (k == 'p' || k == 'P') paused = !paused;
    if (k == 'v' || k == 'V') view3D = !view3D;
    if (k == '1' || k == '2') { mode = k - '0'; newGame(); }
    if (paused || state == OVER || state == SETTLE) return;
    if ((k == 'a' || k == 'A') && hook > -1) hook -= 0.2f;
    if ((k == 'd' || k == 'D') && hook < 1) hook += 0.2f;
    if (state != AIM) return;
    if ((k == 'q' || k == 'Q') && aimDeg > -15) aimDeg -= 1;
    if ((k == 'e' || k == 'E') && aimDeg < 15) aimDeg += 1;
    if (k == ' ') {
        float speed = 3.5f + power * 0.07f, a = aimDeg * PI / 180;
        ballVX = speed * sin(a); ballVZ = speed * cos(a);
        standBefore = standing(); timer = 0; state = ROLL;
    }
}
void special(int k, int, int) {
    if (paused || state != AIM) return;
    float lim = halfW() - BALL_R;
    if (k == GLUT_KEY_LEFT && ballX > -lim) ballX -= 0.05f;
    if (k == GLUT_KEY_RIGHT && ballX < lim) ballX += 0.05f;
    if (k == GLUT_KEY_UP && power < 100) power += 5;
    if (k == GLUT_KEY_DOWN && power > 10) power -= 5;
}
int main(int argc, char **argv) {
    glutInit(&argc, argv);
    glutInitDisplayMode(GLUT_DOUBLE | GLUT_RGB | GLUT_DEPTH);
    glutInitWindowSize(W, H);
    glutCreateWindow("10-Pin Bowling");
    loadBest();
    newGame();
    glutDisplayFunc(display);
    glutReshapeFunc(reshape);
    glutKeyboardFunc(keyboard);
    glutSpecialFunc(special);
    glutTimerFunc(16, update, 0);
    glutMainLoop();
    return 0;
}
