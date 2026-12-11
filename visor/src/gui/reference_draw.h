static double ref_sin(double x) {
  const double pi = 3.141592653589793;
  x -= (INT64)(x / (2 * pi)) * (2 * pi);
  if (x > pi)
    x -= 2 * pi;
  if (x < -pi)
    x += 2 * pi;
  if (x > pi / 2)
    x = pi - x;
  if (x < -pi / 2)
    x = -pi - x;
  double q = x * x;
  return x * (1 - q * (1. / 6 - q * (1. / 120 - q * (1. / 5040 - q / 362880))));
}
static ref_point apply_ref(ref_matrix m, double x, double y) {
  return (ref_point){m.a * x + m.c * y + m.x, m.b * x + m.d * y + m.y};
}
static ref_matrix compose_ref(ref_matrix m, ref_matrix n) {
  ref_point p = apply_ref(m, n.x, n.y);
  return (ref_matrix){m.a * n.a + m.c * n.b,
                      m.b * n.a + m.d * n.b,
                      m.a * n.c + m.c * n.d,
                      m.b * n.c + m.d * n.d,
                      p.x,
                      p.y};
}
static ref_matrix pivot_ref(double x, double y, double angle, double scale,
                            double dx, double dy) {
  double a = scale * ref_sin(angle + 1.57079632679), b = scale * ref_sin(angle);
  return (ref_matrix){
      a, b, -b, a, x + dx - a * x + b * y, y + dy - b * x - a * y};
}
static ref_point invert_ref(ref_matrix m, double x, double y) {
  double det = m.a * m.d - m.b * m.c;
  x -= m.x;
  y -= m.y;
  return (ref_point){(m.d * x - m.c * y) / det, (m.a * y - m.b * x) / det};
}
// Inverse sample each destination row, clipped to the transformed quad.
static void ref_quad(scene_t *s, int i, ref_matrix m, double left,
                     double right) {
  icon_t *im = s->ref.tex[i];
  double h = im->height;
  ref_point p[4] = {apply_ref(m, left, 0), apply_ref(m, right, 0),
                    apply_ref(m, right, h), apply_ref(m, left, h)};
  int top = s->view.y + s->view.h, bottom = s->view.y;
  for (int j = 0; j < 4; j++) {
    top = lo(top, (int)p[j].y - 1);
    bottom = hi(bottom, (int)p[j].y + 2);
  }
  double det = m.a * m.d - m.b * m.c;
  int du = (int)(65536 * m.d / det), dv = (int)(-65536 * m.b / det);
  for (int y = hi(top, s->view.y); y < lo(bottom, s->view.y + s->view.h); y++) {
    double l = 1e8, r = -1e8;
    for (int j = 0; j < 4; j++) {
      ref_point a = p[j], b = p[(j + 1) % 4];
      double yy = y + .5;
      if ((a.y <= yy && yy < b.y) || (b.y <= yy && yy < a.y)) {
        double x = a.x + (yy - a.y) * (b.x - a.x) / (b.y - a.y);
        if (x < l)
          l = x;
        if (x > r)
          r = x;
      }
    }
    int first = hi(s->view.x, (int)(l + .5)),
        end = lo(s->view.x + s->view.w, (int)(r + .5));
    if (first >= end)
      continue;
    ref_point uv = invert_ref(m, first + .5, y + .5);
    int u = (int)((uv.x - .5) * 65536), v = (int)((uv.y - .5) * 65536);
    UINT32 *dst = s->g->backbuffer + y * s->g->screen_width + first;
    for (int x = first; x < end; x++, u += du, v += dv, dst++)
      *dst = over(*dst, filtered(im, u >> 8, v >> 8));
  }
}
static void ref_sprite(scene_t *s, int i, ref_matrix m) {
  ref_point p = apply_ref(m, ref_parts[i].x, ref_parts[i].y);
  m.x = p.x;
  m.y = p.y;
  ref_quad(s, i, m, 0, s->ref.tex[i]->width);
}
static int ref_hit(scene_t *s, int x, int y) {
  for (int i = 0; i < 2; i++) {
    ref_matrix m = s->ref.hit[i];
    if (!m.a)
      continue;
    ref_point p = invert_ref(m, x, y);
    int u = (int)(p.x - ref_parts[4 + i].x),
        v = (int)(p.y - ref_parts[4 + i].y);
    icon_t *im = s->ref.tex[4 + i];
    if (u >= 0 && v >= 0 && (UINTN)u < im->width && (UINTN)v < im->height &&
        im->pixels[v * im->width + u] >> 24 > 128)
      return i;
  }
  return -1;
}
static double ref_length(double x, double y) {
  double q = x * x + y * y, v = (x < 0 ? -x : x) + (y < 0 ? -y : y);
  if (v == 0)
    return 0;
  for (int i = 0; i < 3; i++)
    v = .5 * (v + q / v);
  return v;
}
static ref_point bend_ref(double x, double y, double u, ref_point l,
                          ref_point r, double dy, double sag, ref_point lag) {
  double q = 4 * u * (1 - u);
  return (ref_point){x + l.x * (1 - u) + r.x * u + lag.x * q,
                     y + dy + l.y * (1 - u) + r.y * u + (lag.y + sag) * q};
}
static void reference_draw(scene_t *s, UINT64 age, int mix, int lid) {
  ref_scene *f = &s->ref;
  double t = age / 1e6, dt = f->last ? (age - f->last) / 1e6 : 0;
  if (dt > .12)
    dt = .12;
  double k = t < 1.6 ? t / 1.6 : 1, R = k * k * k * (10 + k * (-15 + 6 * k));
  double dy = -3 * R * (1 - ref_sin(t * 1.7 + 1.57079632679));
  double rise = t < 1.1 ? 1 - t / 1.1 : 0;
  ref_matrix view = {(double)s->view.w / 1672, 0,         0,
                     (double)s->view.h / 941,  s->view.x, s->view.y};
  ref_matrix world =
      compose_ref(view, pivot_ref(835, 941, R * .012 * ref_sin(.6 * t + 1), 1,
                                  0, 941 * rise * rise * rise));
  for (int y = 0; y < s->view.h; y++) {
    int c = (y * 256) / s->view.h;
    UINT32 color = blend(0xe4e9f9, 0xe7ebfb, c);
    UINT32 *dst =
        s->g->backbuffer + (s->view.y + y) * s->g->screen_width + s->view.x;
    for (int x = 0; x < s->view.w; x++)
      dst[x] = color;
  }
  ref_matrix body = {1, 0, 0, 1 - dy / 600, 0, 941 * dy / 600};
  ref_sprite(s, 0, compose_ref(world, body));
  double focus = age ? mix / 500. - 1 : 0;
  ref_matrix head = compose_ref(
      world, pivot_ref(840, 590, R * .028 * ref_sin(.68 * t) + .02 * focus * R,
                       1, 0, dy));
  ref_sprite(s, 1, head);
  for(int eye=0;eye<2;eye++){
    // A few milliseconds of inter-eye lag during travel, shared closure.
    int closure=lid;
    if(eye) closure-=lid*(256-lid)/1600;
    int phase=(closure*10+128)/256;
    if(phase)ref_sprite(s,6+eye*10+phase,head);
  }
  ref_matrix arms[2] = {
      pivot_ref(150, 890, R * (-.018 + .019 * ref_sin(.9 * t)), 1, 0, dy),
      pivot_ref(1385, 905, R * (.018 + .022 * ref_sin(.9 * t + .8)), 1, 0, dy)};
  ref_point l = apply_ref(arms[0], 662, 418), r = apply_ref(arms[1], 978, 593);
  double sag = .9 * (ref_length(316, 175) - ref_length(r.x - l.x, r.y - l.y));
  l.x -= 662;
  l.y -= 418 + dy;
  r.x -= 978;
  r.y -= 593 + dy;
  double mid[2] = {(l.x + r.x) / 2, (l.y + r.y) / 2 + dy};
  if (!f->last) {
    for (int j = 0; j < 2; j++) {
      f->velocity[j] = f->angle[j] = f->spin[j] = f->speed[j] = 0;
      f->mid[j] = mid[j];
    }
  }
  for (int j = 0; j < 2; j++) {
    f->velocity[j] += (30 * (mid[j] - f->mid[j]) - 8 * f->velocity[j]) * dt;
    f->mid[j] += f->velocity[j] * dt;
  }
  ref_point lag = {1.6 * (f->mid[0] - mid[0]), 1.6 * (f->mid[1] - mid[1])};
  int count = sizeof(ref_path) / sizeof(ref_path[0]) - 1;
  double sw = (double)f->tex[6]->width / count;
  ref_point a = bend_ref(ref_path[0][0], ref_path[0][1], 0, l, r, dy, sag, lag);
  for (int j = 0; j < count; j++) {
    ref_point b = bend_ref(ref_path[j + 1][0], ref_path[j + 1][1],
                           (j + 1.) / count, l, r, dy, sag, lag);
    // The section inside the fingers follows their exact transform.
    double grip_weight=1.-(j+1)/6.;
    if(grip_weight>0){
      grip_weight*=grip_weight;
      ref_point held=apply_ref(arms[0],ref_path[j+1][0],ref_path[j+1][1]);
      b.x+=(held.x-b.x)*grip_weight;
      b.y+=(held.y-b.y)*grip_weight;
    }
    double dx = b.x - a.x, dy2 = b.y - a.y, len = ref_length(dx, dy2);
    if (len < 0.000001) { a = b; continue; }
    double width = j == count - 1 ? sw : sw + 1.5, scale = (len + 1.8) / width;
    ref_matrix m = {
        dx / len * scale, dy2 / len * scale, -dy2 / len, dx / len, 0, 0};
    m.x = a.x - m.a * j * sw - m.c * 24.5;
    m.y = a.y - m.b * j * sw - m.d * 24.5;
    ref_quad(s, 6, compose_ref(world, m), j * sw, j * sw + width);
    a = b;
  }
  for (int i = 0; i < 2; i++) {
    double x = i ? 897 : 737, y = i ? 652 : 628;
    ref_point at = bend_ref(x, y, i ? .76 : .28, l, r, dy, sag, lag);
    double speed = dt ? (at.x - f->previous[i]) / dt : 0;
    double acc = dt ? (speed - f->speed[i]) / dt : 0;
    acc = acc > 300 ? 300 : acc < -300 ? -300 : acc;
    f->spin[i] += (-22 * f->angle[i] - 3.5 * f->spin[i] + acc * .006) * dt;
    f->angle[i] += f->spin[i] * dt;
    f->previous[i] = at.x;
    f->speed[i] = speed;
    double strength = i ? mix / 1000. : 1 - mix / 1000.;
    f->hit[i] =
        compose_ref(world, pivot_ref(x, y, f->angle[i], 1 + .18 * strength * R,
                                     at.x - x, at.y - y));
    ref_sprite(s, 4 + i, f->hit[i]);
  }
  for (int i = 0; i < 2; i++)
    ref_sprite(s, 2 + i, compose_ref(world, arms[i]));
  f->last = age;
}
