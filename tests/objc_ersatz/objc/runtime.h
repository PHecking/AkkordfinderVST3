// Nur fuer tests/test_au_view.cpp unter Linux: die wenigen benoetigten Teile der Objective-C-Laufzeit.
#pragma once
#include <cstddef>
#include <cstdint>
typedef struct objc_class* Class; typedef struct objc_object* id; typedef const char* SEL; typedef void (*IMP) (); typedef bool BOOL; typedef struct FakeProtocol Protocol;
#define YES true
#define NO false
struct objc_super { id receiver; Class super_class; };
extern "C" {
Class objc_getClass (const char*); Protocol* objc_getProtocol (const char*); Class objc_allocateClassPair (Class, const char*, size_t); void objc_registerClassPair (Class);
BOOL class_addIvar (Class, const char*, size_t, uint8_t, const char*); BOOL class_addMethod (Class, SEL, IMP, const char*); BOOL class_addProtocol (Class, Protocol*); const char* class_getName (Class);
SEL sel_registerName (const char*); void* object_getInstanceVariable (id, const char*, void**); void* object_setInstanceVariable (id, const char*, void*);
void objc_msgSend (); void objc_msgSendSuper ();
}
