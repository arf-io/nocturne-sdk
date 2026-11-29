#include "transitions.h"

#include <string.h>

/* Every operation rounds separately. */
#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

const TransitionInfo transitions[43] = {
    {"glass-dissolve", 0, 0}, {"elastic-pop", 0, 1}, {"lamp-genie", 0, 2}, {"scroll-up", 0, 3},
    {"scroll-down", 0, 4}, {"rail-left", 0, 5}, {"rail-right", 0, 6}, {"rail-top", 0, 7},
    {"rail-bottom", 0, 8}, {"center-aperture", 0, 9}, {"northwest-aperture", 0, 10},
    {"northeast-aperture", 0, 11}, {"southwest-aperture", 0, 12}, {"southeast-aperture", 0, 13},
    {"circular-iris", 0, 14}, {"shard-burst", 0, 15}, {"concertina", 0, 16}, {"portal-fold", 0, 17},
    {"orbital-bloom", 0, 18}, {"venetian", 0, 19}, {"ribbon-unfurl", 0, 20},
    {"silk-dissolve", 1, 0}, {"center-bloom", 1, 9}, {"northwest-bloom", 1, 10},
    {"northeast-bloom", 1, 11}, {"southwest-bloom", 1, 12}, {"southeast-bloom", 1, 13},
    {"circle-bloom", 1, 14}, {"reel-up", 1, 3}, {"reel-down", 1, 4}, {"pocket-left", 1, 5},
    {"pocket-right", 1, 6}, {"pocket-top", 1, 7}, {"pocket-bottom", 1, 8}, {"spring-pop", 1, 1},
    {"ribbon-genie", 1, 2}, {"fragment-scatter", 1, 15}, {"accordion-fold", 1, 16}, {"origami", 1, 21},
    {"vortex-fold", 1, 22}, {"ribbon-unspool", 1, 23}, {"petal-bloom", 1, 24}, {"gravity-well", 1, 25},
};

const TransitionInfo *transition_find(const char *name)
{
    if (!strncmp(name, "window-transition/", 18)) name += 18;
    for (int i = 0; i < 43; ++i)
        if (!strcmp(transitions[i].name, name)) return &transitions[i];
    return NULL;
}

static double minimum(double a, double b) { return a < b ? a : b; }
static double maximum(double a, double b) { return a > b ? a : b; }

static double polar(double x, double y)
{
    double a = look_abs(x), b = look_abs(y), lo = 0, hi = 90;
    for (int i = 0; i < 24; i++) {
        const double m = (lo + hi) * .5;
        if (a * look_sin(m) < b * look_cos(m)) lo = m; else hi = m;
    }
    double angle = (lo + hi) * .5;
    if (x < 0) angle = 180 - angle;
    if (y < 0) angle = -angle;
    return angle;
}

static double angle_of(double x, double y)
{
    if (x == 0 && y == 0) return 0;
    double ax = look_abs(x), ay = look_abs(y), lo = 0, hi = 90;
    for (int i = 0; i < 36; i++) {
        const double m = (lo + hi) * .5;
        if (ax * look_sin(m) < ay * look_cos(m)) lo = m; else hi = m;
    }
    double a = (lo + hi) * .5;
    if (x < 0) a = 180 - a;
    if (y < 0) a = -a;
    return a;
}

Vec3 transition_native_point(const TransitionWindow *w, double u, double v, double visibility, double *opacity)
{
    const double p = look_clamp(visibility, 0, 1), q = 1 - p, W = w->width, H = w->height;
    double x = (u - .5) * W, y = (.5 - v) * H, z = 0, alpha = 1;
    const int a = w->algorithm;
    if (p <= 0) { *opacity = 0; return v3(x, y, z); }
    if (p >= 1) { *opacity = 1; return v3(x, y, z); }
    if (w->profile) {
        const double dx = (u - .5) * W, dy = (v - .5) * H;
        switch (a) {
        case 0: alpha = p; break;
        case 1: { const double scale = p + look_sin(p * 180) * w->overshoot;
            x = dx * scale; y = -H * .5 + (1 - v) * H * scale; alpha = minimum(1, p * 3); break; }
        case 2: { const double scale = look_pow_positive(p, .5 + v * 1.4);
            x = dx * scale + look_sin(v * 180) * q * w->bend; y = -H * .5 + (1 - v) * H * p; alpha = minimum(1, p * 3); break; }
        case 3: case 4: y = (a == 3 ? H * .5 - v * H * p : -H * .5 + (1 - v) * H * p); alpha = minimum(1, p * 4); break;
        case 5: case 6: x = dx + (a == 5 ? -1 : 1) * W * q; if (x < -W * .5 || x > W * .5) alpha = 0; break;
        case 7: case 8: y = -dy + (a == 7 ? 1 : -1) * H * q; if (y < -H * .5 || y > H * .5) alpha = 0; break;
        case 9: x *= p; y *= p; alpha = minimum(1, p * 2); break;
        case 10: case 11: case 12: case 13: {
            const double ax = (a == 10 || a == 12) ? -W * .5 : W * .5, ay = (a == 10 || a == 11) ? H * .5 : -H * .5;
            x = ax + (x - ax) * p; y = ay + (y - ay) * p; alpha = minimum(1, p * 2); break; }
        case 14: if (look_sqrt((2 * u - 1) * (2 * u - 1) + (2 * v - 1) * (2 * v - 1)) > look_sqrt(2) * p) alpha = 0; break;
        case 15: { const uint32_t block = (uint32_t)(u * W / 3) + (uint32_t)(v * H / 2) * 101;
            const double r = look_random(w->seed, block, 22);
            x = dx + (2 * u - 1) * q * q * w->scatter + (r - .5) * q * 6;
            y = -dy - (2 * v - 1) * q * q * w->scatter * .5 - q * q * 8; alpha = p; break; }
        case 16: x *= p; y -= look_sin(u * W * .5 * 180 / LOOK_PI) * q * 3; alpha = p; break;
        case 21: x *= look_cos(q * 90); y -= look_abs(2 * u - 1) * look_sin(q * 180) * H * .35 * (u < .5 ? -1 : 1); alpha = p; break;
        case 22: case 25: { const double angle = q * (a == 22 ? 540 : 180), scale = p * p;
            x = (dx * look_cos(angle) - dy * 2 * look_sin(angle)) * scale;
            y = -(dx * look_sin(angle) + dy * 2 * look_cos(angle)) * scale * .5; alpha = p; break; }
        case 23: { const double t = look_clamp(p * 1.6 - v * .6, 0, 1);
            x = dx * t; y = -dy * t - look_sin((v * H * .55 + q * 4) * 180 / LOOK_PI) * q * 3; alpha = t; break; }
        case 24: { const double petal = .78 + .22 * look_cos(polar(2 * u - 1, 2 * v - 1) * 6), scale = look_clamp(p / petal, 0, 1);
            x *= scale; y *= scale; alpha = scale; break; }
        default: x *= p; y *= p; alpha = p; break;
        }
    } else {
        switch (a) {
        case 0: alpha = p; break;
        case 1: { const double scale = p + w->overshoot * look_sin(p * 540) * look_sin(p * 180);
            x *= scale; y *= scale; alpha = minimum(1, p * 4); break; }
        case 2: x = x * (p + q * (1 - v) * (1 - v) * (1 - v) * .18) + (w->anchor_x - .5) * W * q * (.2 + .8 * v);
            y = y * p + (.5 - w->anchor_y) * H * q; z = look_sin(v * 180) * q * W * .3; alpha = minimum(1, p * 5); break;
        case 3: case 4: y = a == 3 ? H * .5 - v * H * p : -H * .5 + (1 - v) * H * p; z = look_sin(v * 360) * q * 2; alpha = minimum(1, p * 8); break;
        case 5: case 6: x = a == 5 ? -W * .5 + u * W * p : W * .5 - (1 - u) * W * p; alpha = minimum(1, p * 6); break;
        case 7: case 8: y = a == 7 ? H * .5 - v * H * p : -H * .5 + (1 - v) * H * p; alpha = minimum(1, p * 6); break;
        case 9: x *= p; y *= p; break;
        case 10: case 11: case 12: case 13:
            x = (a == 10 || a == 12) ? -W * .5 + u * W * p : W * .5 - (1 - u) * W * p;
            y = (a == 10 || a == 11) ? H * .5 - v * H * p : -H * .5 + (1 - v) * H * p; break;
        case 14: alpha = p; break;
        case 15: { const int fu = (int)(u * 6), fv = (int)(v * 4);
            const double angle = (fu * 71 + fv * 113 + w->seed) % 360;
            x += look_cos(angle) * q * w->scatter; y += look_sin(angle) * q * w->scatter * .7;
            z = q * ((fu + fv) % 3 - 1) * 12; alpha = p * p; break; }
        case 16: y *= p; z = look_sin(v * 180 * w->folds) * q * W * .13; alpha = minimum(1, p * 5); break;
        case 17: { const double angle = q * 360, ox = x;
            x = (x * look_cos(angle) - y * look_sin(angle)) * p; y = (ox * look_sin(angle) + y * look_cos(angle)) * p;
            z = q * 30; alpha = minimum(1, p * 3); break; }
        case 18: { const double angle = q * 180, ox = x;
            x = (x * look_cos(angle) - y * look_sin(angle)) * p;
            y = (ox * look_sin(angle) + y * look_cos(angle)) * p + look_sin(q * 180) * H;
            z = look_sin(q * 180) * W; alpha = look_sqrt(p); break; }
        case 19: { const double stripe = look_floor(v * w->folds), mid = (stripe + .5) / w->folds;
            y = (.5 - mid) * H + (mid - v) * H * p; z = look_sin(q * 90) * (v - mid) * H * 2; alpha = p; break; }
        case 20: { const double angle = q * (u - .5) * 720;
            x *= p; y = y * p + look_sin(angle) * H * q * .5; z = look_cos(angle) * q * W * .3; alpha = minimum(1, p * 4); break; }
        default: x *= p; y *= p; alpha = p; break;
        }
    }
    *opacity = look_clamp(alpha, 0, 1);
    return v3(x, y, z);
}

Vec3 transition_source_point(const TransitionWindow *w, double u, double v, double visibility, double *opacity)
{
    const double p = look_clamp(visibility, 0, 1), q = 1 - p, W = w->width, H = w->height;
    double x = (u - .5) * W, y = (.5 - v) * H, z = 0, alpha = 1;
    const int a = w->algorithm;
    if (!w->profile) {
        switch (a) {
        case 0: alpha = p; break;
        case 1: { const double scale = p + w->overshoot * look_source_sin_precise(p * LOOK_PI * 3) * look_source_sin_precise(p * LOOK_PI);
            x *= scale; y *= scale; alpha = minimum(1, p * 4); break; }
        case 2: x = x * (p + q * (1 - v) * (1 - v) * (1 - v) * .18) + (w->anchor_x - .5) * W * q * (.2 + .8 * v);
            y = y * p + (.5 - w->anchor_y) * H * q; z = look_source_sin_precise(v * LOOK_PI) * q * W * .3; alpha = minimum(1, p * 5); break;
        case 3: case 4: y = a == 3 ? H * .5 - v * H * p : -H * .5 + (1 - v) * H * p;
            z = look_source_sin_precise(v * LOOK_PI * 2) * q * 2; alpha = minimum(1, p * 8); break;
        case 5: case 6: x = a == 5 ? -W * .5 + u * W * p : W * .5 - (1 - u) * W * p; alpha = minimum(1, p * 6); break;
        case 7: case 8: y = a == 7 ? H * .5 - v * H * p : -H * .5 + (1 - v) * H * p; alpha = minimum(1, p * 6); break;
        case 9: x *= p; y *= p; break;
        case 10: case 11: case 12: case 13:
            x = (a == 10 || a == 12) ? -W * .5 + u * W * p : W * .5 - (1 - u) * W * p;
            y = (a == 10 || a == 11) ? H * .5 - v * H * p : -H * .5 + (1 - v) * H * p; break;
        case 14: alpha = p; break;
        case 15: { const int fu = (int)(u * 6), fv = (int)(v * 4);
            double angle = (double)fu * 71 + (double)fv * 113 + w->seed;
            angle -= 360 * look_floor(angle / 360);
            angle = angle * LOOK_PI / 180;
            x += look_source_cos(angle) * q * w->scatter; y += look_source_sin_precise(angle) * q * w->scatter * .7;
            z = q * ((fu + fv) % 3 - 1) * 12; alpha = p * p; break; }
        case 16: y *= p; z = look_source_sin_precise(v * LOOK_PI * w->folds) * q * W * .13; alpha = minimum(1, p * 5); break;
        case 17: { const double angle = q * LOOK_PI * 2, ox = x;
            x = (x * look_source_cos(angle) - y * look_source_sin_precise(angle)) * p;
            y = (ox * look_source_sin_precise(angle) + y * look_source_cos(angle)) * p; z = q * 30; alpha = minimum(1, p * 3); break; }
        case 18: { const double angle = q * LOOK_PI, ox = x;
            x = (x * look_source_cos(angle) - y * look_source_sin_precise(angle)) * p;
            y = (ox * look_source_sin_precise(angle) + y * look_source_cos(angle)) * p + look_source_sin_precise(q * LOOK_PI) * H;
            z = look_source_sin_precise(q * LOOK_PI) * W; alpha = look_sqrt(p); break; }
        case 19: { const double stripe = look_floor(v * w->folds), mid = (stripe + .5) / w->folds;
            y = (.5 - mid) * H + (mid - v) * H * p; z = look_source_sin_precise(q * LOOK_PI / 2) * (v - mid) * H * 2; alpha = p; break; }
        case 20: { const double angle = q * (u - .5) * LOOK_PI * 4;
            x *= p; y = y * p + look_source_sin_precise(angle) * H * q * .5; z = look_source_cos(angle) * q * W * .3;
            alpha = minimum(1, p * 4); break; }
        default: x *= p; y *= p; alpha = p; break;
        }
    } else {
        if (p <= 0) { *opacity = 0; return v3(x, y, z); }
        const double U = u * (W - 1), V = v * (H - 1), cx = (W - 1) * .5, cy = (H - 1) * .5;
        const double nx = (U - cx) / maximum(1, cx), ny = (V - cy) / maximum(1, cy);
        x = U; y = V;
        switch (a) {
        case 0: alpha = p; break;
        case 9: case 10: case 11: case 12: case 13: {
            const double ax = a == 10 || a == 12 ? 0 : a == 9 || a == 11 || a == 13 ? W - 1 : cx;
            const double ay = a == 9 || a == 10 || a == 11 ? 0 : a == 12 || a == 13 ? H - 1 : cy;
            x = ax + (U - ax) * p; y = ay + (V - ay) * p; alpha = minimum(1, p * 2); break; }
        case 14: if (look_sqrt(nx * nx + ny * ny) > 1.4142135623730950488 * p) { *opacity = 0; return v3((u - .5) * W, (.5 - v) * H, 0); } break;
        case 3: case 4: { const double edge = a == 3 ? 0 : H - 1; y = edge + (V - edge) * p;
            if (V > 1 && p < .08) { *opacity = 0; return v3((u - .5) * W, (.5 - v) * H, 0); }
            alpha = minimum(1, p * 4); break; }
        case 5: case 6: case 7: case 8:
            if (a == 5) x = U - W * q;
            if (a == 6) x = U + W * q;
            if (a == 7) y = V - H * q;
            if (a == 8) y = V + H * q;
            if (x < 0 || x >= W || y < 0 || y >= H) { *opacity = 0; return v3((u - .5) * W, (.5 - v) * H, 0); }
            break;
        case 1: { const double scale = p + look_sin(p * 180) * w->overshoot;
            x = cx + (U - cx) * scale; y = H - 1 + (V - H + 1) * scale; alpha = minimum(1, p * 3); break; }
        case 2: { const double row = V / H, scale = look_pow_positive(p, .5 + row * 1.4);
            x = cx + (U - cx) * scale + look_sin(row * 180) * q * w->bend; y = H - 1 + (V - H + 1) * p; alpha = minimum(1, p * 3); break; }
        case 15: { double block = look_floor(U / 3) + look_floor(V / 2) * 101;
            block -= 4294967296.0 * look_floor(block / 4294967296.0);
            const uint32_t index = (uint32_t)block;
            const double r = look_hash(w->seed ^ ((index + 1u) * 2654435769u)) / 4294967296.0;
            x = U + nx * q * q * w->scatter + (r - .5) * q * 6; y = V + ny * q * q * w->scatter * .5 + q * q * 8; alpha = p; break; }
        case 16: x = cx + (U - cx) * p; y = V + look_sin(U * .5 * 180 / LOOK_PI) * q * 3; alpha = p; break;
        case 21: { const double fold = nx < 0 ? -1 : 1;
            x = cx + (U - cx) * look_cos(q * 90); y = V + look_abs(nx) * look_sin(q * 180) * H * .35 * fold; alpha = p; break; }
        case 22: case 25: { const double angle = q * (a == 22 ? 540 : 180), scale = p * p, dx = U - cx, dy = (V - cy) * 2;
            x = cx + (dx * look_cos(angle) - dy * look_sin(angle)) * scale;
            y = cy + (dx * look_sin(angle) + dy * look_cos(angle)) * scale * .5; alpha = p; break; }
        case 23: { const double t = look_clamp(p * 1.6 - V / H * .6, 0, 1);
            x = cx + (U - cx) * t; y = cy + (V - cy) * t + look_sin((V * .55 + q * 4) * 180 / LOOK_PI) * q * 3; alpha = t; break; }
        case 24: { const double petal = .78 + .22 * look_cos(angle_of(nx, ny) * 6), scale = look_clamp(p / petal, 0, 1);
            x = cx + (U - cx) * scale; y = cy + (V - cy) * scale; alpha = scale; break; }
        default: break;
        }
        x = (x - cx) * W / maximum(1, W - 1);
        y = (cy - y) * H / maximum(1, H - 1);
    }
    *opacity = alpha;
    return v3(x, y, z);
}

bool transition_shape_contains(int shape, double u, double v)
{
    if (shape < 0 || shape > 9 || u < 0.0 || u > 1.0 || v < 0.0 || v > 1.0) return false;
    const double x = look_abs(u - 0.5) * 2.0, y = look_abs(v - 0.5) * 2.0;
    switch (shape) {
    case 0: return true;
    case 1: { const double ax = x > 0.78 ? (x - 0.78) / 0.22 : 0.0, ay = y > 0.65 ? (y - 0.65) / 0.35 : 0.0;
        return ax * ax + ay * ay <= 1.0; }
    case 2: return x * x + y * y <= 1.0;
    case 3: return x <= 1.0 - y * 0.32;
    case 4: return x + y <= 1.0;
    case 5: { if (x < 0.5) return true; const double dx = (x - 0.5) * 2.0; return dx * dx + y * y <= 1.0; }
    case 6: return !((u < 0.075 || u > 0.925) && look_abs(v - 0.5) < 0.14);
    case 7: return x * x * x * x + y * y * y * y <= 1.0;
    case 8: { const double dx = u - 0.5, dy = v - 0.5, radius = look_texture_sqrt(dx * dx + dy * dy);
        if (radius == 0.0) return true;
        const double c = dx / radius, c2 = c * c, c6 = 32.0 * c2 * c2 * c2 - 48.0 * c2 * c2 + 18.0 * c2 - 1.0;
        return x * x + y * y <= 0.78 + 0.22 * c6; }
    case 9: return v > 0.04 + 0.04 * look_texture_sin(u * 13.0) && v < 0.94 + 0.035 * look_texture_cos(u * 15.0);
    default: return false;
    }
}
