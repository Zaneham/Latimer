/*
 * math.h — freestanding IEEE-754 math declarations for Latimer WebAssembly.
 *
 * (c) 2026 Zane Hambly.
 */

#ifndef LT_WASM_MATH_H
#define LT_WASM_MATH_H

/* sqrt — principal square root of @x in binary64. @x: input operand. */
double sqrt(double x);
/* sqrtf — principal square root of @x in binary32. @x: input operand. */
float  sqrtf(float x);
/* floor — largest integral double not greater than @x. @x: input operand. */
double floor(double x);
/* ceil — smallest integral double not less than @x. @x: input operand. */
double ceil(double x);
/* trunc — integral double nearest to @x toward zero. @x: input operand. */
double trunc(double x);
/* nearbyint — round @x to nearest even integral double. @x: input operand. */
double nearbyint(double x);
/* fma — fused (@x * @y) + @z with a single rounding. @x,@y,@z: operands. */
double fma(double x, double y, double z);
/* fmaf — fused (@x * @y) + @z in binary32. @x,@y,@z: operands. */
float  fmaf(float x, float y, float z);
/* ldexp — multiply @x by 2^@exp without intermediate overflow. @x: sig, @exp: power. */
double ldexp(double x, int exp);
/* log2 — base-2 logarithm of @x in binary64. @x: positive operand. */
double log2(double x);
/* log2f — base-2 logarithm of @x in binary32. @x: positive operand. */
float  log2f(float x);
/* exp2 — base-2 exponential 2^@x in binary64. @x: exponent operand. */
double exp2(double x);
/* exp2f — base-2 exponential 2^@x in binary32. @x: exponent operand. */
float  exp2f(float x);
/* sin — trigonometric sine of @x radians in binary64. @x: angle in radians. */
double sin(double x);
/* sinf — trigonometric sine of @x radians in binary32. @x: angle in radians. */
float  sinf(float x);
/* cos — trigonometric cosine of @x radians in binary64. @x: angle in radians. */
double cos(double x);
/* cosf — trigonometric cosine of @x radians in binary32. @x: angle in radians. */
float  cosf(float x);
/* tanh — hyperbolic tangent of @x in binary64. @x: input operand. */
double tanh(double x);
/* tanhf — hyperbolic tangent of @x in binary32. @x: input operand. */
float  tanhf(float x);

#endif /* LT_WASM_MATH_H */
