// Projects can override the default player configuration in playerConfig.js.
import { Keys, Player, Scene } from "@northstar/engine";

const hasPawn = Scene.findPawn() !== null;
Player.configure({
    enabled: hasPawn,
    eyeHeight: 1.45,
    character: null,
    camera: {
        toggleKey: Keys.V,
        transitionSeconds: 0.45,
        minDistance: 0.5,
        maxDistance: 10,
        wheelStep: 0.7
    },
    look: {
        mouseSensitivity: 0.0024, maxPitch: 1.4,
        gamepadYawSpeed: 2.5, gamepadPitchSpeed: 2.1,
        aimOnRightMouse: true
    },
    movement: {
        jumpKey: Keys.Space,
        walkKey: Keys.Control,
        walkScale: 1.48 / 2.95,
        sprintKey: Keys.Shift
    },
    footsteps: {
        enabled: true,
        walkStride: 1.25, runStride: 1.65, sprintStride: 1.9,
        runSpeed: 2.215, sprintSpeed: 3.695
    },
    interaction: {
        enabled: hasPawn,
        useKey: Keys.E, range: 3.6,
        radius: 0.28, impulse: 9
    },
    session: {
        pauseKey: Keys.Escape,
        exitKey: Keys.F10,
        title: "NorthStarCpp | WASD Move | V View | Wheel Zoom"
    }
});
