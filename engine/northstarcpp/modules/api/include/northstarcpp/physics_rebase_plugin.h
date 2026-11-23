// NorthStarCpp - provider-native reversible spatial translation.
// Optional physics extension: original NorthStarPhysicsApi ABI is unchanged.
// Capture, validate, apply, restore and free MUST run on exclusive physics owner
// thread between fixed simulation steps (never a render/TaskGraph worker).
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
#define NORTHSTARCPP_PHYSICS_REBASE_ABI 0x50524201u
typedef struct NorthStarPhysicsRebaseApi {
    uint32_t abi_version;
    uint32_t size;
    void* (*capture)(void const* world);
    int (*validate)(void const* world, void const* capture,
                    double dx,double dy,double dz);
    // Must allow restore even if apply partially succeeds or returns 0.
    int (*apply)(void* world,void const* capture,double dx,double dy,double dz);
    int (*restore)(void* world,void const* capture);
    void (*release)(void* capture);
} NorthStarPhysicsRebaseApi;
#ifdef __cplusplus
}
#endif
