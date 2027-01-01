#pragma once
#include <cstddef>
extern "C" {
typedef double CGFloat;
struct CGPoint { CGFloat x, y; };
struct CGSize { CGFloat width, height; };
struct CGRect { CGPoint origin; CGSize size; };
typedef struct CGContext* CGContextRef;
void CGContextSaveGState (CGContextRef);
void CGContextRestoreGState (CGContextRef);
void CGContextScaleCTM (CGContextRef, CGFloat, CGFloat);
void CGContextClipToRect (CGContextRef, CGRect);
void CGContextSetRGBFillColor (CGContextRef, CGFloat, CGFloat, CGFloat, CGFloat);
void CGContextSetRGBStrokeColor (CGContextRef, CGFloat, CGFloat, CGFloat, CGFloat);
void CGContextSetLineWidth (CGContextRef, CGFloat);
void CGContextSetLineDash (CGContextRef, CGFloat, const CGFloat*, size_t);
void CGContextBeginPath (CGContextRef);
void CGContextClosePath (CGContextRef);
void CGContextMoveToPoint (CGContextRef, CGFloat, CGFloat);
void CGContextAddLineToPoint (CGContextRef, CGFloat, CGFloat);
void CGContextAddArcToPoint (CGContextRef, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat);
void CGContextAddCurveToPoint (CGContextRef, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat, CGFloat);
void CGContextClip (CGContextRef);
typedef struct CGColorSpace* CGColorSpaceRef;
typedef struct CGGradient* CGGradientRef;
typedef unsigned int CGGradientDrawingOptions;
CGColorSpaceRef CGColorSpaceCreateDeviceRGB (void);
void CGColorSpaceRelease (CGColorSpaceRef);
CGGradientRef CGGradientCreateWithColorComponents (CGColorSpaceRef, const CGFloat*, const CGFloat*, size_t);
void CGGradientRelease (CGGradientRef);
void CGContextDrawLinearGradient (CGContextRef, CGGradientRef, CGPoint, CGPoint, CGGradientDrawingOptions);
void CGContextFillPath (CGContextRef);
void CGContextStrokePath (CGContextRef);
void CGContextFillRect (CGContextRef, CGRect);
void CGContextFillEllipseInRect (CGContextRef, CGRect);
}
static inline CGRect CGRectMake (CGFloat x, CGFloat y, CGFloat w, CGFloat h) { return {{x, y}, {w, h}}; }
