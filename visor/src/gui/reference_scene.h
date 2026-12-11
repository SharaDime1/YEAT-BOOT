// Affine transforms in the Canvas artwork's 1672 x 941 coordinate system.
typedef struct {
  double x, y;
} ref_point;
typedef struct {
  double a, b, c, d, x, y;
} ref_matrix;
typedef struct {
  icon_t *tex[27];
  ref_matrix hit[2];
  double mid[2], velocity[2], angle[2], spin[2], previous[2], speed[2];
  UINT64 last;
} ref_scene;
