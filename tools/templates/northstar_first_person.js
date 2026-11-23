// NorthStar First Person Platform — project-owned gameplay.
// Copyright (C) 2026 Kayla's Systems — Kayla Verner.
// The engine implements input, physics, camera and rendering, never these rules.
import { Input, Player, Scene, Collision, Physics, UI, Events, Session, Logger, Camera } from "@northstar/engine";

(() => {
    "use strict";
    const projectTitle = "__NORTHSTAR_PROJECT_TITLE__";
    const KEY = Object.freeze({
        W: 87, A: 65, S: 83, D: 68, JUMP: 32, USE: 69,
        ESCAPE: 27, EXIT: 121 // F10
    });
    const config = Object.freeze({
        mouseSensitivity: 0.0024, maxPitch: 1.4,
        interactRange: 3.6, interactRadius: 0.28,
        pushImpulse: 9, eyeHeight: 1.45
    });
    let yaw = 0, pitch = 0, paused = false;
    let previousJump = false, previousUse = false;
    let previousPause = false, previousExit = false;
    let playerIndex = -1;

    const pressed = key => Input.isDown(key);
    const controller = () => {
        for (let i = 0; i < 4; ++i) {
            const pad = Input.gamepad(i);
            if (pad) return pad;
        }
        return null;
    };
    function title() {
        UI.setTitle(paused
            ? projectTitle + " | PAUSED"
            : projectTitle + " | WASD Move | Mouse Look | Space Jump | E Push");
    }
    function playerObject() {
        return Player.index;
    }
    function interact() {
        const eye = Player.eye();
        const dx = Math.sin(yaw) * Math.cos(pitch);
        const dy = Math.sin(pitch);
        const dz = Math.cos(yaw) * Math.cos(pitch);
        const hit = Collision.sweepSphere(eye, {
            x: eye.x + dx * config.interactRange,
            y: eye.y + dy * config.interactRange,
            z: eye.z + dz * config.interactRange
        }, config.interactRadius, playerIndex);
        if (!hit) return;
        const object = Scene.get(hit.index);
        if (object && object.mass > 0 && !object.player) {
            Physics.applyImpulse(hit.index, {
                x: dx * config.pushImpulse,
                y: dy * config.pushImpulse + 1.2,
                z: dz * config.pushImpulse
            });
        }
    }
    Events.on("start", () => {
        playerIndex = playerObject();
        if (playerIndex < 0) throw Error("Scene has no player actor");
        Player.setEyeHeight(config.eyeHeight);
        Logger.info("Project-controlled first-person gameplay initialized");
        title();
    });
    Events.on("update", deltaTime => {
        const pad = controller();
        const buttons = pad ? pad.buttons : 0;
        const pauseKey = pressed(KEY.ESCAPE) || Boolean(buttons & 0x0010);
        if (pauseKey && !previousPause) {
            paused = !paused;
            Session.pause(paused);
            title();
        }
        previousPause = pauseKey;
        const exitKey = pressed(KEY.EXIT) || Boolean(buttons & 0x0020);
        if (exitKey && !previousExit) Session.quit();
        previousExit = exitKey;
        if (paused) {
            Player.move(0, 0);
            return;
        }
        const pointer = Input.pointerDelta();
        yaw += pointer.x * config.mouseSensitivity +
            (pad ? pad.rightX * 2.5 * deltaTime : 0);
        pitch = Math.max(-config.maxPitch,
            Math.min(config.maxPitch, pitch - pointer.y * config.mouseSensitivity +
                (pad ? pad.rightY * 2.1 * deltaTime : 0)));
        if (Math.abs(yaw) > Math.PI) yaw %= 2 * Math.PI;
        Camera.setAngles(yaw, pitch);

        let horizontal = Number(pressed(KEY.D)) - Number(pressed(KEY.A)) +
            (pad ? pad.leftX + Number(Boolean(buttons & 0x0008)) -
                Number(Boolean(buttons & 0x0004)) : 0);
        let forward = Number(pressed(KEY.W)) - Number(pressed(KEY.S)) +
            (pad ? pad.leftY + Number(Boolean(buttons & 0x0001)) -
                Number(Boolean(buttons & 0x0002)) : 0);
        const length = Math.hypot(horizontal, forward);
        if (length > 1) { horizontal /= length; forward /= length; }
        Player.move(
            horizontal * Math.cos(yaw) + forward * Math.sin(yaw),
            forward * Math.cos(yaw) - horizontal * Math.sin(yaw));

        const jump = pressed(KEY.JUMP) || Boolean(buttons & 0x1000);
        if (jump && !previousJump) Player.jump();
        previousJump = jump;

        const use = pressed(KEY.USE) || Boolean(buttons & 0x4000);
        if (use && !previousUse) interact();
        previousUse = use;
    });
    Events.on("stop", () => {
        Logger.info("Project-controlled first-person gameplay stopped");
    });
})();
