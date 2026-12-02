# Compile a generated copy of one pinned upstream translation unit.
# No modification to the vendored submodule and no change to its class ABI.
set(_original "${JOLT_PHYSICS_SOURCE_DIR}/Jolt/Physics/Constraints/ContactConstraintManager.cpp")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_original}")
file(READ "${_original}" _source)
set(_marker "using namespace literals;")
string(FIND "${_source}" "${_marker}" _found)
if(_found LESS 0)
    message(FATAL_ERROR "Jolt solved-contact hook: unsupported upstream source")
endif()
string(REPLACE "${_marker}" [=[
using namespace literals;

// NorthStar read-only velocity-solver telemetry, fixed before any world starts.
using NorthStarSolvedContactFn = void (*)(ContactListener*, const Body&, const Body&,
    RVec3Arg, RVec3Arg, Vec3Arg, float, float) noexcept;
NorthStarSolvedContactFn gNorthStarSolvedContact = nullptr;
]=] _source "${_source}")
set(_marker "table[(int)constraint.mBody1->GetMotionType()][(int)constraint.mBody2->GetMotionType()](constraint, *mWriteCache);")
string(FIND "${_source}" "${_marker}" _found)
if(_found LESS 0)
    message(FATAL_ERROR "Jolt solved-contact hook: solver anchor not found")
endif()
string(REPLACE "${_marker}" [=[
table[(int)constraint.mBody1->GetMotionType()][(int)constraint.mBody2->GetMotionType()](constraint, *mWriteCache);
        // The solver has finished these contacts; read actual normal lambdas.
        if (gNorthStarSolvedContact != nullptr && mContactListener != nullptr)
        {
            const auto &manifold = mWriteCache->FromHandle(constraint.mCachedManifoldHandle)->GetValue();
            const auto t1 = constraint.mBody1->GetCenterOfMassTransform();
            const auto t2 = constraint.mBody2->GetCenterOfMassTransform();
            for (uint32 i = 0; i < constraint.mNumContactPoints; ++i)
            {
                const auto &cp = manifold.mContactPoints[i];
                if (cp.mNonPenetrationLambda > 0.0f)
                    gNorthStarSolvedContact(mContactListener, *constraint.mBody1, *constraint.mBody2,
                        t1 * Vec3::sLoadFloat3Unsafe(cp.mPosition1),
                        t2 * Vec3::sLoadFloat3Unsafe(cp.mPosition2),
                        constraint.GetWorldSpaceNormal(), cp.mNonPenetrationLambda,
                        constraint.mCombinedFriction);
            }
        }
]=] _source "${_source}")
set(_generated "${CMAKE_CURRENT_BINARY_DIR}/generated/jolt/ContactConstraintManager.cpp")
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/generated/jolt")
set(_write TRUE)
if(EXISTS "${_generated}")
    file(READ "${_generated}" _previous)
    if(_previous STREQUAL _source)
        set(_write FALSE)
    endif()
endif()
if(_write)
    file(WRITE "${_generated}" "${_source}")
endif()
get_target_property(_sources Jolt SOURCES)
set(_index -1)
set(_n 0)
foreach(_entry IN LISTS _sources)
    if(_entry MATCHES "[/\\\\]ContactConstraintManager[.]cpp$")
        if(NOT _index EQUAL -1)
            message(FATAL_ERROR "Jolt solved-contact hook: duplicate source")
        endif()
        set(_index ${_n})
    endif()
    math(EXPR _n "${_n}+1")
endforeach()
if(_index LESS 0)
    message(FATAL_ERROR "Jolt solved-contact hook: original source not in target")
endif()
list(REMOVE_AT _sources ${_index})
list(INSERT _sources ${_index} "${_generated}")
set_property(TARGET Jolt PROPERTY SOURCES "${_sources}")
