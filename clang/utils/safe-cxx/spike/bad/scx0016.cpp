// expect: field 'x' has no default value; a constructor that forgets it leaves garbage there [SCX0016]
// example: SCX0016
struct Point {
  int x;
  int y;
};
