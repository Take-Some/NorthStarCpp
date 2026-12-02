// IDE completion and diagnostics for NorthStarCpp's class-based JavaScript SDK.
// Runtime import resolution is handled by NorthStar ScriptRuntime, not Node.js.
// Current runtime supports static named imports from "@northstar/engine" only.
// Input enum declarations are GENERATED from the classes in input/*.js.
// Run: python tools/dev/generate_input_typings.py
// Verify: python tools/dev/generate_input_typings.py --check
declare module "@northstar/engine" {
    export interface Vector3 {
        x: number;
        y: number;
        z: number;
    }

    /** Script-facing spatial contract: local coordinates in engine world units.
     * This is the single declared Vector3 shape used by public services.
     * V8's JavaScript number is IEEE-754 double, while native local vectors are f32.
     * Native adapters own precision, validation and coordinate-frame conversion.
     */
    export type WorldPosition = Readonly<Vector3>;
    /** Read-only native world authority snapshot, available at runtime via
     * global engine.world.originSnapshot() (null when no SceneWorld exists).
     * Rebasing remains native-only at a fixed-tick barrier.
     */
    export interface WorldOriginSnapshot {
        readonly position: WorldPosition;
        /** Decimal uint64 string; do not lose high bits in JavaScript number. */
        readonly revision: string;
    }
    /** Read-only native capability exposed through global engine.world.
     * No World Origin mutation method is available to untrusted scripts.
     */
    export interface WorldRuntimeAPI {
        originSnapshot(): WorldOriginSnapshot | null;
    }

    export interface CameraAngles {
        yaw: number;
        pitch: number;
    }

    export type CameraView = "first_person" | "third_person";

    export interface CameraOptions {
        initialMode?: CameraView;
        toggleKey?: number;
        transitionSeconds?: number;
        minDistance?: number;
        maxDistance?: number;
        wheelStep?: number;
    }

    export interface CameraViewController {
        start(): void;
        stop(): void;
        update(): void;
        mode(): string;
        distance(): number;
        setMode(mode: CameraView, duration?: number): CameraView;
        toggle(): CameraView;
    }

    export interface CameraCutsceneOptions {
        loop?: boolean;
        entrySeconds?: number;
        exitSeconds?: number;
    }
    export interface CameraCutsceneState {
        active: boolean;
        time: number;
        shot: string;
    }
    export interface CameraLensState {
        active: boolean;
        focusMetres: number;
        apertureF: number;
        exposureEV: number;
        motionBlur: number;
        letterbox: number;
        dofStrength: number;
    }
    /** Authored event delivered with camera.cues on the game thread. */
    export interface CameraCutsceneCue {
        time: number;
        type: "animation" | "audio" | "dialogue" | "event" | "overlay";
        lane: string;
        target: string;
        action: string;
        value: string;
    }

    export class Camera {
        static available(): boolean;
        static mode(): string;
        static setMode(mode: string, seconds?: number): void;
        static angles(): CameraAngles;
        static setAngles(yaw: number, pitch: number): void;
        static followDistance(): number;
        static setFollowDistance(distance: number): void;
        static setZoom(amount: number): void;
        /** One-shot post-effect offset, metres and seconds. */
        static shake(amplitudeMetres: number, seconds: number): void;
        /** Physical first-person sight kick, recovered by a spring. */
        static recoil(pitchRadians: number, yawRadians?: number,
            recoverySeconds?: number): void;
        /** Teleport/shot cut: clear follow interpolation but preserve active track time. */
        static cut(): void;
        /** Play one cinematic rail from the active VFS. */
        static playTrack(path: string, loop?: boolean,
                         blendSeconds?: number): void;
        /** Play a multi-shot cutscene; returns to the gameplay view. */
        static playCutscene(path: string, options?: CameraCutsceneOptions): void;
        static stopCutscene(exitSeconds?: number): void;
        static pauseCutscene(paused?: boolean): void;
        static seekCutscene(seconds: number): void;
        static cutsceneState(): CameraCutsceneState;
        static lensState(): CameraLensState;
        /** World-space pose uses radians for yaw, pitch and roll. */
        static pushShot(
            source: string,
            pose: {position: Vector3; yaw: number; pitch: number;
                   roll?: number; fovY?: number},
            priority?: number, blendSeconds?: number): void;
        static clearShot(source: string): void;
        static clearShots(): void;
        static activeShot(): string;
        /** VFS gameplay/camera_presets.json. */
        static applyPreset(id: string): void;
        static createViewController(options?: CameraOptions): CameraViewController;
        static lookAt(source: string, position: Vector3, target: Vector3,
            options?: {fovY?: number;priority?: number;blendSeconds?: number}): void;
    }

    // BEGIN GENERATED INPUT ENUMS: tools/dev/generate_input_typings.py
    /** Keyboard Virtual-Key codes, generated from input/Keys.js. */
    export class Keys {
        static readonly Digit0: 0x30;
        static readonly Digit1: 0x31;
        static readonly Digit2: 0x32;
        static readonly Digit3: 0x33;
        static readonly Digit4: 0x34;
        static readonly Digit5: 0x35;
        static readonly Digit6: 0x36;
        static readonly Digit7: 0x37;
        static readonly Digit8: 0x38;
        static readonly Digit9: 0x39;
        static readonly A: 0x41;
        static readonly B: 0x42;
        static readonly C: 0x43;
        static readonly D: 0x44;
        static readonly E: 0x45;
        static readonly F: 0x46;
        static readonly G: 0x47;
        static readonly H: 0x48;
        static readonly I: 0x49;
        static readonly J: 0x4A;
        static readonly K: 0x4B;
        static readonly L: 0x4C;
        static readonly M: 0x4D;
        static readonly N: 0x4E;
        static readonly O: 0x4F;
        static readonly P: 0x50;
        static readonly Q: 0x51;
        static readonly R: 0x52;
        static readonly S: 0x53;
        static readonly T: 0x54;
        static readonly U: 0x55;
        static readonly V: 0x56;
        static readonly W: 0x57;
        static readonly X: 0x58;
        static readonly Y: 0x59;
        static readonly Z: 0x5A;
        static readonly F1: 0x70;
        static readonly F2: 0x71;
        static readonly F3: 0x72;
        static readonly F4: 0x73;
        static readonly F5: 0x74;
        static readonly F6: 0x75;
        static readonly F7: 0x76;
        static readonly F8: 0x77;
        static readonly F9: 0x78;
        static readonly F10: 0x79;
        static readonly F11: 0x7A;
        static readonly F12: 0x7B;
        static readonly F13: 0x7C;
        static readonly F14: 0x7D;
        static readonly F15: 0x7E;
        static readonly F16: 0x7F;
        static readonly F17: 0x80;
        static readonly F18: 0x81;
        static readonly F19: 0x82;
        static readonly F20: 0x83;
        static readonly F21: 0x84;
        static readonly F22: 0x85;
        static readonly F23: 0x86;
        static readonly F24: 0x87;
        static readonly Cancel: 0x03;
        static readonly Backspace: 0x08;
        static readonly Tab: 0x09;
        static readonly Clear: 0x0C;
        static readonly Enter: 0x0D;
        static readonly Shift: 0x10;
        static readonly Control: 0x11;
        static readonly Alt: 0x12;
        static readonly Pause: 0x13;
        static readonly CapsLock: 0x14;
        static readonly Kana: 0x15;
        static readonly Hangeul: 0x15;
        static readonly Hangul: 0x15;
        static readonly ImeOn: 0x16;
        static readonly Junja: 0x17;
        static readonly Final: 0x18;
        static readonly Hanja: 0x19;
        static readonly Kanji: 0x19;
        static readonly ImeOff: 0x1A;
        static readonly Escape: 0x1B;
        static readonly Convert: 0x1C;
        static readonly Nonconvert: 0x1D;
        static readonly Accept: 0x1E;
        static readonly Modechange: 0x1F;
        static readonly Space: 0x20;
        static readonly PageUp: 0x21;
        static readonly PageDown: 0x22;
        static readonly End: 0x23;
        static readonly Home: 0x24;
        static readonly ArrowLeft: 0x25;
        static readonly ArrowUp: 0x26;
        static readonly ArrowRight: 0x27;
        static readonly ArrowDown: 0x28;
        static readonly Select: 0x29;
        static readonly Print: 0x2A;
        static readonly Execute: 0x2B;
        static readonly PrintScreen: 0x2C;
        static readonly Insert: 0x2D;
        static readonly Delete: 0x2E;
        static readonly Help: 0x2F;
        static readonly LeftMeta: 0x5B;
        static readonly RightMeta: 0x5C;
        static readonly ContextMenu: 0x5D;
        static readonly Sleep: 0x5F;
        static readonly Numpad0: 0x60;
        static readonly Numpad1: 0x61;
        static readonly Numpad2: 0x62;
        static readonly Numpad3: 0x63;
        static readonly Numpad4: 0x64;
        static readonly Numpad5: 0x65;
        static readonly Numpad6: 0x66;
        static readonly Numpad7: 0x67;
        static readonly Numpad8: 0x68;
        static readonly Numpad9: 0x69;
        static readonly NumpadMultiply: 0x6A;
        static readonly NumpadAdd: 0x6B;
        static readonly NumpadSeparator: 0x6C;
        static readonly NumpadSubtract: 0x6D;
        static readonly NumpadDecimal: 0x6E;
        static readonly NumpadDivide: 0x6F;
        static readonly NavigationView: 0x88;
        static readonly NavigationMenu: 0x89;
        static readonly NavigationUp: 0x8A;
        static readonly NavigationDown: 0x8B;
        static readonly NavigationLeft: 0x8C;
        static readonly NavigationRight: 0x8D;
        static readonly NavigationAccept: 0x8E;
        static readonly NavigationCancel: 0x8F;
        static readonly NumLock: 0x90;
        static readonly ScrollLock: 0x91;
        static readonly OemNecEqual: 0x92;
        static readonly OemFjJisho: 0x92;
        static readonly OemFjMasshou: 0x93;
        static readonly OemFjTouroku: 0x94;
        static readonly OemFjLoya: 0x95;
        static readonly OemFjRoya: 0x96;
        static readonly LeftShift: 0xA0;
        static readonly RightShift: 0xA1;
        static readonly LeftControl: 0xA2;
        static readonly RightControl: 0xA3;
        static readonly LeftAlt: 0xA4;
        static readonly RightAlt: 0xA5;
        static readonly BrowserBack: 0xA6;
        static readonly BrowserForward: 0xA7;
        static readonly BrowserRefresh: 0xA8;
        static readonly BrowserStop: 0xA9;
        static readonly BrowserSearch: 0xAA;
        static readonly BrowserFavorites: 0xAB;
        static readonly BrowserHome: 0xAC;
        static readonly VolumeMute: 0xAD;
        static readonly VolumeDown: 0xAE;
        static readonly VolumeUp: 0xAF;
        static readonly MediaNextTrack: 0xB0;
        static readonly MediaPreviousTrack: 0xB1;
        static readonly MediaStop: 0xB2;
        static readonly MediaPlayPause: 0xB3;
        static readonly LaunchMail: 0xB4;
        static readonly LaunchMediaSelect: 0xB5;
        static readonly LaunchApp1: 0xB6;
        static readonly LaunchApp2: 0xB7;
        static readonly Semicolon: 0xBA;
        static readonly Equal: 0xBB;
        static readonly Comma: 0xBC;
        static readonly Minus: 0xBD;
        static readonly Period: 0xBE;
        static readonly Slash: 0xBF;
        static readonly Backquote: 0xC0;
        static readonly BracketLeft: 0xDB;
        static readonly Backslash: 0xDC;
        static readonly BracketRight: 0xDD;
        static readonly Quote: 0xDE;
        static readonly Oem8: 0xDF;
        static readonly OemAx: 0xE1;
        static readonly IntlBackslash: 0xE2;
        static readonly IcoHelp: 0xE3;
        static readonly Ico00: 0xE4;
        static readonly Processkey: 0xE5;
        static readonly IcoClear: 0xE6;
        static readonly Packet: 0xE7;
        static readonly OemReset: 0xE9;
        static readonly OemJump: 0xEA;
        static readonly OemPa1: 0xEB;
        static readonly OemPa2: 0xEC;
        static readonly OemPa3: 0xED;
        static readonly OemWsctrl: 0xEE;
        static readonly OemCusel: 0xEF;
        static readonly OemAttn: 0xF0;
        static readonly OemFinish: 0xF1;
        static readonly OemCopy: 0xF2;
        static readonly OemAuto: 0xF3;
        static readonly OemEnlw: 0xF4;
        static readonly OemBacktab: 0xF5;
        static readonly Attn: 0xF6;
        static readonly Crsel: 0xF7;
        static readonly Exsel: 0xF8;
        static readonly Ereof: 0xF9;
        static readonly Play: 0xFA;
        static readonly Zoom: 0xFB;
        static readonly Noname: 0xFC;
        static readonly Pa1: 0xFD;
        static readonly OemClear: 0xFE;
        static readonly Back: 0x08;
        static readonly Return: 0x0D;
        static readonly Ctrl: 0x11;
        static readonly Menu: 0x12;
        static readonly Left: 0x25;
        static readonly Right: 0x27;
        static readonly Up: 0x26;
        static readonly Down: 0x28;
        static readonly Prior: 0x21;
        static readonly Next: 0x22;
        static readonly Snapshot: 0x2C;
        static readonly ShiftLeft: 0xA0;
        static readonly ShiftRight: 0xA1;
        static readonly ControlLeft: 0xA2;
        static readonly ControlRight: 0xA3;
        static readonly AltLeft: 0xA4;
        static readonly AltRight: 0xA5;
        static readonly MetaLeft: 0x5B;
        static readonly MetaRight: 0x5C;
        static readonly DeleteForward: 0x2E;
        static readonly Oem1: 0xBA;
        static readonly OemPlus: 0xBB;
        static readonly OemComma: 0xBC;
        static readonly OemMinus: 0xBD;
        static readonly OemPeriod: 0xBE;
        static readonly Oem2: 0xBF;
        static readonly Oem3: 0xC0;
        static readonly Oem4: 0xDB;
        static readonly Oem5: 0xDC;
        static readonly Oem6: 0xDD;
        static readonly Oem7: 0xDE;
        static readonly Oem102: 0xE2;
    }

    /** Gamepad bitmasks, generated from input/GamepadButtons.js. */
    export class GamepadButtons {
        static readonly DPadUp: 0x0001;
        static readonly DPadDown: 0x0002;
        static readonly DPadLeft: 0x0004;
        static readonly DPadRight: 0x0008;
        static readonly Start: 0x0010;
        static readonly Back: 0x0020;
        static readonly LeftThumb: 0x0040;
        static readonly RightThumb: 0x0080;
        static readonly LeftShoulder: 0x0100;
        static readonly RightShoulder: 0x0200;
        static readonly A: 0x1000;
        static readonly B: 0x2000;
        static readonly X: 0x4000;
        static readonly Y: 0x8000;
        static readonly Jump: 0x1000;
        static readonly Interact: 0x4000;
    }
    // END GENERATED INPUT ENUMS

    export interface GamepadState {
        buttons: number;
        leftX: number;
        leftY: number;
        rightX: number;
        rightY: number;
    }

    export class InputAction {
        constructor(key: number, gamepadButton?: number | null);
        held(gamepad?: GamepadState | null): boolean;
        pressed(gamepad?: GamepadState | null): boolean;
        reset(): void;
    }
    export class Input {
        static readonly Keys: typeof Keys;
        static readonly GamepadButtons: typeof GamepadButtons;
        static isDown(key: number): boolean;
        static mouseDown(button: number): boolean;
        static pointerDelta(): {x: number; y: number};
        static wheelDelta(): number;
        static gamepad(index: number): GamepadState | null;
        static firstGamepad(maxPlayers?: number): GamepadState | null;
        static hasButton(gamepad: GamepadState | null, button: number): boolean;
        static action(key: number, gamepadButton?: number | null,
                      gamepad?: GamepadState | null): boolean;
        static axis(positiveKey: number, negativeKey: number, analogue?: number,
                    gamepadPositive?: number | null, gamepadNegative?: number | null,
                    gamepad?: GamepadState | null): number;
        static createAction(key: number, gamepadButton?: number | null): InputAction;
        /** Normalize diagonal movement without amplifying analog input. */
        static normalized2D(x: number, y: number): {x: number; y: number};
    }

    export interface AudioRequest {
        asset: string;
        /** NAC track ID or prefix. Ignored options are rejected for WAV. */
        clip?: string;
        variation?: number;
        gain?: number;
        /** Optional 3D source position for NAC voice playback. */
        position?: Vector3;
        spatialProfile?: "default" | "long_range";
    }
    export class AudioVoice {
        private constructor();
        readonly id:number;
        readonly active:boolean;
        stop():boolean;
        setGain(gain:number):this;
        setPosition(position:Vector3):this;
        dispose():boolean;
    }
    export class Audio {
        static setListener(position:Vector3,forward?:Vector3,up?:Vector3):boolean;
        static supportsVoices():boolean;
        static playVoice(request:AudioRequest | string,
            options?:Omit<AudioRequest,"asset">):AudioVoice;
        /** Policy-free playback, requires a native provider. */
        static play(request: AudioRequest | string,
            options?: Omit<AudioRequest, "asset">): number | void;
        static playWav(path: string): number;
        /** Spatial NAC playback where provider voices ABI 2 is available. */
        static playNacAt(path:string,clip:string,position:Vector3,
            variation?:number,gain?:number):number;
        /** Play a matching clip variant from a NEF8/NAC pack through engine.audio. */
        static playNac(path: string, prefix: string,
                       variation?: number, gain?: number): number;
    }

    export interface PlayerFootstepEvent {
        actor: number;
        sequence: number;
        surface: "dirt" | "grass" | "metal" | "mud" | "snow" |
                 "stone" | "water" | "wood";
        /** Physical surface material from the hit triangle, 0 if unknown. */
        materialId?: number;
        triangleIndex?: number;
        gait: "walk" | "run" | "sprint";
        speed: number;
        position: Vector3;
    }

    export type NavigationFormation = "column" | "pairs" | "wedge";
    export interface NavigationGroup {
        /** Stable scene ID of the current leader; changes on leader removal. */
        readonly leader:string;
        /** Ordered, distinct followers, excluding the leader. */
        readonly followers:ReadonlyArray<string>;
        readonly formation:NavigationFormation;
        readonly spacing:number;
    }
    export interface NavigationStatus {
        readonly state:"idle" | "waiting" | "moving" | "blocked" | "arrived" | "paused";
        readonly hasGoal:boolean;
        readonly partial:boolean;
        readonly waypointIndex:number;
        readonly waypointCount:number;
        readonly goal:Readonly<Vector3> | null;
    }
    export class Navigation {
        static available():boolean;
        /** Assign a movement goal; a follower leaves its group. */
        static moveTo(entity:string | Entity | AuthoredEntityHandle,
            destination:Vector3):boolean;
        /** Stop movement; a follower leaves its group. */
        static stop(entity:string | Entity | AuthoredEntityHandle):boolean;
        /** Replace the ordered followers, or pass [] to disband this leader's group.
         * Members of another group must leave it explicitly before joining. */
        static setGroup(leader:string | Entity | AuthoredEntityHandle,
            followers:ReadonlyArray<string | Entity | AuthoredEntityHandle>,
            options?:{formation?:NavigationFormation,spacing?:number}):boolean;
        /** Query by leader or follower; returns null when ungrouped. */
        static getGroup(entity:string | Entity | AuthoredEntityHandle):NavigationGroup | null;
        /** Remove one member. Removing the leader promotes the first remaining follower. */
        static removeFromGroup(entity:string | Entity | AuthoredEntityHandle):boolean;
        /** Disband the group containing this leader or follower. */
        static disbandGroup(entity:string | Entity | AuthoredEntityHandle):boolean;
        /** Inspect the native planner/motor state without starting navigation work. */
        static status(entity:string | Entity | AuthoredEntityHandle):NavigationStatus;
        /** Whether a movement goal is active, including planning or blocked states. */
        static isMoving(entity:string | Entity | AuthoredEntityHandle):boolean;
    }

    export class Events {
        static available(): boolean;
        static on(event: "environment.wind.changed"|"environment.wind.gust",
                  callback: (payload: SkyWindEvent) => void): () => boolean;
        static on(event: string, callback: (payload: any) => void): () => boolean;
        static off(event: string, callback: (payload: any) => void): boolean;
        static once(event: string, callback: (payload: any) => void): () => boolean;
        static emit(event: string, payload?: unknown): number;
        /** Queue a payload by reference for explicit flush. Returns false when 256 events are pending. */
        static enqueue(event: string, payload?: unknown, priority?: number): boolean;
        /** Fire up to limit queued events, highest priority first. Equal priorities fire in arrival order.
         * Payload contracts run at dispatch. Events added by listeners wait for the next flush. */
        static flush(limit?: number): number;
        static define(event: string, validator?: ((payload: any) => boolean) | null): void;
        static scope(): {
            on(event: string, callback: (payload: any) => void): () => boolean;
            dispose(): void;
        };
        static history(limit?: number):
            ReadonlyArray<Readonly<{sequence: number; name: string}>>;
        static stats(): Readonly<{
            declared: number;
            emitted: number;
            emittedByEvent: Readonly<Record<string, number>>;
            subscribers: number;
            byEvent: Readonly<Record<string, number>>;
        }>;
    }

    export interface AnimationClip {
        name: string;
        source: string; // Virtual path to .ycd
        clip: string;   // Clip identifier inside the .ycd
        /** Signed actor yaw in degrees, with the step and recovery timings in seconds. */
        turn?: Readonly<{ degrees:number; begin:number; end:number; finish:number }>;
    }

    export interface CharacterResources {
        model: string;     // Virtual path to .ydd
        skeleton: string;  // Virtual path to .ymt
        material: string;  // Virtual path to .ymat
        textures: string;  // Virtual path to .ytd
        animationLibrary?: string; // XML manifest of playable YCD clips
        animations?: AnimationClip[]; // Optional overrides or legacy inline catalog
    }

    export interface CharacterStates {
        /** Project-defined animation labels remain authored data. */
        [state:string]:string | undefined;
        idle?: string;
        walking?: string;
        running?: string;
        sprinting?: string;
        jumping?: string;
        falling?: string;
        landingSoft?: string;
        landingMedium?: string;
        landingHard?: string;
        obstacleBrace?: string;
        crouchIdle?: string;
    }

    export interface CharacterTuning {
        walkSpeed?: number;
        walkToRun?: number;
        runToSprint?: number;
        gaitHysteresis?: number;
        teleportSpeed?: number;
        airborneSpeed?: number;
        headingSeconds?: number;
        jumpHoldSeconds?: number;
    }

    export interface CharacterAnimationContext {
        dt: number;
        entityIndex: number;
        position: Vector3;
        heading: number;
        speed: number;
        moving: boolean;
        airborne: boolean;
        animation: string;
        elapsed: number;
        suggested: string;
    }

    /** Character-owned locomotion and optional, authored contact sounds. */
    export interface CharacterFootstepOptions {
        enabled?: boolean;
        walkStride?: number;
        runStride?: number;
        sprintStride?: number;
        runSpeed?: number;
        sprintSpeed?: number;
        sounds?: Readonly<Record<string, string | {
            asset: string;
            clip?: string;
            clips?: Partial<Record<"walk"|"run"|"sprint", string>>;
            gain?: number;
        }>>;
    }
    export interface CharacterOptions {
        /** Optional when the project renders an existing scene Pawn itself. */
        resources?: CharacterResources;
        prefab?: string;
        entityName?: string;
        renderedByProject?: boolean;
        /** Let the shared model look in the camera direction. Defaults to true. */
        headLook?: boolean;
        /** Map the native source skeleton's facing axis to +Z Pawn forward.
         * For the RED4 woman_base rig: -Z, -1, 180 degrees. */
        presentation?: {
            forwardAxis?: "+Z" | "-Z";
            yawSign?: 1 | -1;
            yawOffsetDegrees?: number;
        };
        firstPersonViewmodel?: {
            forward?:number;drop?:number;right?:number;
            armPitch?:number;ads?:boolean;
        };
        footsteps?: CharacterFootstepOptions;
        /** Grounded locomotion reference speeds in metres per second. */
        locomotion?: {
            walkSpeed?:number;runSpeed?:number;sprintSpeed?:number;
            walkToRun?:number;runToSprint?:number;
            movementThreshold?:number;hysteresis?:number;
            smoothingSeconds?:number;
            minPlaybackRate?:number;maxPlaybackRate?:number;
        };
        states?: CharacterStates;
        tuning?: CharacterTuning;
        initialHeading?: number;
        hideInFirstPerson?: boolean;
        /** Optional native motor snapshot supplied by an external character controller. */
        motionState?: (sceneIndex:number) => CharacterMotionInput | null;
        selectAnimation?: (context: CharacterAnimationContext) => string;
    }

    export interface CharacterController {
        start(sceneIndex: number): void;
        update(deltaTime: number): void;
        stop(): void;
        state(): Readonly<{
            active: boolean;
            entityIndex: number;
            animation: string;
            heading: number;
            travelHeading: number;
            elapsed: number;
        }>;
    }

    export type CharacterAction = "jump" | "apex" | "fall" | "land" |
        "obstacle" | "stumble" | "trip" | "recover" |
        "move.start" | "move.stop" | "state.changed";
    export type CharacterMotionInput = Pick<PlayerMotionState,"grounded" | "state"> &
        Partial<Omit<PlayerMotionState,"grounded" | "state">>;
    export interface CharacterActionEvent extends PlayerActionEvent {
        readonly action: CharacterAction;
        readonly source: "player" | "ai";
        readonly velocity: Readonly<Vector3>;
    }
    /** Engine-native rig-compatible appearance slots; never respawns the actor. */
    export type AppearanceSlot = "Head" | "Hair" | "UpperBody" |
        "LowerBody" | "Footwear" | "Accessories";
    export interface AppearanceComponentAPI {
        readonly slots: readonly AppearanceSlot[];
        equip(index:number,slot:AppearanceSlot,model:string,section?:string):string;
        unequip(index:number,slot:AppearanceSlot):string;
        slot(index:number,slot:AppearanceSlot):string;
        reset(index:number):boolean;
        /** Scene-V3-compatible payload; place inside the game's SaveGame JSON. */
        serialize(index:number):string;
        /** Validate and restore source paths, maintaining the same actor ID. */
        restore(index:number,payload:string):string;
    }
    export interface PopulationPreset { readonly id:string; readonly prefab:string; readonly model:string; readonly slots:Readonly<Record<string,string>>; readonly rig:string; readonly graph:string; readonly candidate:boolean; }
    export type WardrobeCategory = "Head"|"Hair"|"UpperBody"|"LowerBody"|"Footwear"|"Headwear"|"Eyewear"|"Neckwear"|"InnerTop"|"Outerwear";
    export interface WardrobeOptions { seed?:number; rig?:string; includeCandidates?:boolean; }
    export interface WardrobeItem {
        readonly id:string; readonly category:WardrobeCategory;
        readonly model:string; readonly rig:string; readonly candidate:boolean;
    }
    export interface WardrobeLook {
        readonly id:string; readonly rig:string; readonly prefab:string; readonly model:string;
        readonly items:Readonly<Partial<Record<WardrobeCategory,string|null>>>;
        readonly layers:Readonly<{inner:string|null;outer:string|null}>;
        readonly coverage:Readonly<{policy:string;visibleSkin:readonly string[];hiddenRawBody:boolean}>|null;
        readonly slots:Readonly<Partial<Record<"Head"|"Hair"|"UpperBody"|"LowerBody"|"Footwear"|"Accessories",string>>>;
        readonly candidate:boolean; readonly visualVerified:false;
    }
    export interface CharacterWardrobe {
        list(category?:WardrobeCategory):readonly WardrobeItem[];
        generate():WardrobeLook;
    }
    export interface CharacterPopulation {
        readonly capacity:number; readonly size:number;
        nextPreset():PopulationPreset;
        nextLook():WardrobeLook|PopulationPreset;
        spawn(position:Vector3,options?:{collision?:boolean}):Readonly<{actor:Entity;preset:string;rig:string;look:WardrobeLook|PopulationPreset}>;
        setMotion(actor:Entity,options?:{speed?:number;action?:""|"relaxed"|"upstairs"|"downstairs"|"upslope"|"downslope"|"start"|"stop"|"left"|"right"}):void;
        despawn(actor:Entity):boolean;
        clear():void;
    }
    export class Character {
        static readonly appearance: AppearanceComponentAPI;
        static createPopulation(options?: WardrobeOptions & {randomize?:boolean}): CharacterPopulation;
        static createWardrobe(options?:WardrobeOptions):CharacterWardrobe;
        static createController(options: CharacterOptions): CharacterController;
        static readonly Controller:
            (new (options: CharacterOptions) => CharacterController) | null;
        /** Post-physics action for a possessed Pawn or an engine AI Pawn. */
        static on(action: CharacterAction | "action",
            handler:(event: CharacterActionEvent)=>void):()=>boolean;
    }
    export type EndorphinState = "idle" | "walk" | "run" | "sprint" |
        "jumping" | "falling" | "landingSoft" | "landingMedium" |
        "landingHard" | "obstacleBrace" | "crouchIdle";
    export class Endorphin {
        constructor(locomotion?: CharacterOptions["locomotion"],
            tuning?:CharacterTuning, initialHeading?:number);
        readonly heading:number;
        /** Select the landing reaction from native impact/fall measurements. */
        land(options?:{impactSpeed?:number;fallDistance?:number}):void;
        static canProbe():boolean;
        /** Test support below the actor; ignore its scene index when supplied. */
        static probeSupport(position:Vector3,index?:number):boolean;
        /** Resolve an authored label for a supported locomotion/reaction state. */
        static animationLabel(state:EndorphinState,states?:CharacterStates|null):string;
        react(event:Pick<CharacterActionEvent,"action"> &
            Partial<Pick<CharacterActionEvent,"impactSpeed"|"fallDistance">>):void;
        sample(position:Vector3, deltaTime:number,
            options?:{motion?:(CharacterMotionInput & {crouched?:boolean})|null;
                      probeGround?:()=>boolean}): {
                state:EndorphinState;
                gait:"idle"|"walk"|"run"|"sprint";
                phase:"idle"|"starting"|"moving"|"stopping"|"braking"|
                    "takeoff"|"airborne"|"reacting";
                heading:number;
                travelHeading:number;
                direction:{x:number;z:number};
                speed:number;
                airborne:boolean;
                playbackRate:number;
            };
    }

    export interface PlayerConfiguration {
        enabled: boolean;
        eyeHeight?: number;
        character?: CharacterOptions | null;
        /** Player gameplay profile: the shared weapon controller validates
         *  its additional muzzle/ejection socket requirements at startup. */
        weapon?: {enabled:false} | (Partial<WeaponProfile> & {
            enabled:true;prefab:string;magazineSize:number;
            reserveAmmo:number;roundsPerSecond:number;
            reloadSeconds:number;range:number;sweepRadius:number;
        });
        camera?: CameraOptions;
        look?: {
            mouseSensitivity?: number;
            /** RMB fine-aim multiplier in first person, 0.1..1.0. */
            adsSensitivityMultiplier?: number;
            maxPitch?: number;
            gamepadYawSpeed?: number;
            gamepadPitchSpeed?: number;
            aimOnRightMouse?: boolean;
        };
        movement?: {jumpKey?: number; sprintKey?: number;
                    walkKey?: number; walkScale?: number};
        /** Backward-compatible alias. Prefer character.footsteps. */
        footsteps?: CharacterFootstepOptions;
        interaction?: {
            enabled?: boolean;
            useKey?: number;
            range?: number;
            radius?: number;
            impulse?: number;
        };
        session?: {
            pauseKey?: number;
            exitKey?: number;
            title?: string;
        };
    }

    export interface PlayerMotionState {
        readonly pawn:string;
        readonly state:"idle"|"moving"|"jumping"|"falling";
        readonly horizontalSpeed:number;
        readonly verticalSpeed:number;
        readonly velocity?:Readonly<Vector3>;
        /** World metres/second from the moving base, zero on stable ground. */
        readonly supportVelocity?:Readonly<{x:number;z:number}>;
        /** Pawn velocity relative to its physical support, used for gait. */
        readonly relativeVelocity?:Readonly<Vector3>;
        readonly relativeHorizontalSpeed?:number;
        readonly fallDistance:number;
        readonly impactSpeed:number;
        readonly grounded:boolean;
        readonly moving:boolean;
        readonly landed:boolean;
    }
    export interface PlayerActionEvent extends Omit<PlayerMotionState,"landed"> {
        readonly previous:string;
    }
    export class Player {
        static configure(config: PlayerConfiguration): Readonly<PlayerConfiguration>;
        /** Hot-swap prefab + YMT/YDD/YTD/YMAT/YCD; retain possessed Pawn/camera. */
        static switchCharacter(prefab: string): Readonly<CharacterOptions>;
        static readonly config: Readonly<PlayerConfiguration>;
        static readonly enabled: boolean;
        static readonly index: number;
        static readonly entityId: string | null;
        static readonly hasPawn: boolean;
        static readonly inventory:PlayerInventory;
        /** Throw a readable error if no native Pawn is possessed. */
        static requirePawn(): SceneEntity;
        static possess(id: string | number): void;
        static unpossess(): void;
        static sprint(active: boolean): void;
        static readonly paused: boolean;
        static setIndex(index: number): void;
        static setPaused(paused: boolean): void;
        static move(worldX: number, worldZ: number): void;
        /** Requested movement input, independent of externally moved platforms. */
        static motion(): {x: number; z: number};
        /** True physics-frame locomotion state; null before simulation. */
        static motionState(): PlayerMotionState | null;
        /** Native post-physics event, for example Player.on("land", callback). */
        static on(action: string, handler:(event: PlayerActionEvent)=>void):()=>boolean;
        static once(action: string, handler:(event: PlayerActionEvent)=>void):()=>boolean;
        /** Physics contact query. Surface uses the collider's authored tag. */
        static ground(): {
            grounded: boolean;
            surface: "dirt" | "grass" | "metal" | "mud" | "snow" |
                     "stone" | "water" | "wood";
            objectIndex?: number;
            materialId?: number;
            triangleIndex?: number;
        };
        static jump(): void;
        static eye(): Vector3;
        static setEyeHeight(height: number): void;
    }

    export interface SceneEntity {
        index: number;
        id?: string;
        parent?: number | string | null;
        name?: string;

        mass?: number;
        size?: number;
        position: Vector3;
    }

    /** Runtime-only box collider / optional VFS OBJ visual. */
    export interface SpawnOptions {
        name?: string;
        position: Vector3;
        size?: number;
        /** Native model visual scale, independent of the collision proxy. */
        scale?: Vector3;
        mass?: number;
        color?: number;
        asset?: string;
        layer?: string;
        parent?: Entity | string | null;
        collision?: boolean;
    }

    /** Non-owning view of a living actor root, including authored visuals. */
    export interface EntityRootHandle {
        readonly root: Entity | AuthoredEntityHandle;
        readonly alive: boolean;
    }
    /** Type of a result from Prefab.instantiate/Factory.prefab; no named runtime constructor. */
    export interface PrefabInstance extends EntityRootHandle {
        readonly root: Entity;
        readonly entities: readonly Entity[];
        destroy(): number;
    }

    export class Prefab {
        /** Native VFS descriptor access remains owned by the prefab adapter. */
        static readDescriptor(path: string): unknown;
        /** Instantiate supported Scene V3 .nprefab objects via VFS. */
        static instantiate(path: string, options?: {position?: Vector3; collision?: boolean; mass?: number; physics?: "authored"|"visual"}): PrefabInstance;
    }

    export class Entity {
        readonly id: string;
        readonly index: number;
        readonly alive: boolean;
        readonly snapshot: SceneEntity | null;
        readonly position: Vector3 | null;
        getComponent<T=unknown>(name:string):T;
        hasComponent(name:string):boolean;
        setComponent(name:string,value:Record<string,unknown>):this;
        setPosition(position: Vector3): this;
        setRotation(eulerDegrees: Vector3): this;
        setColor(rgb: number): this;
        applyImpulse(impulse: Vector3): this;
        destroy(): boolean;
    }

    export class AuthoredEntityHandle {
        private constructor();
        readonly id: string;
        readonly index: number;
        readonly alive: boolean;
        readonly snapshot: SceneEntity | null;
        readonly position: Vector3 | null;
        getComponent<T=unknown>(name:string):T;
        hasComponent(name:string):boolean;
        setComponent(name:string,value:Record<string,unknown>):this;
        setPosition(position: Vector3): this;
        setRotation(eulerDegrees: Vector3): this;
    }

    export class Scene {
        static readPrefab(path: string): unknown;
        static available(): boolean;
        static moveRuntime(id: string, position: Vector3): void;
        static rotateRuntime(id: string, rotation: Vector3): void;
        static destroyRuntime(id: string): void;
        /** Scene indices remain stable; destroyed runtime slots appear as null. */
        static objects(start?: number, count?: number): (SceneEntity | null)[];
        static spawn(options: SpawnOptions): Entity;
        static objectCount(): number;
        static get(index: number): SceneEntity | null;
        static iterate(pageSize?: number): IterableIterator<SceneEntity>;
        static findByName(name: string): SceneEntity | null;
        static requireByName(name: string): SceneEntity;
        /** Reuse authored Entity: non-owning handle, no second prefab instance. */
        static handleByName(name: string): AuthoredEntityHandle | null;
        static handle(index: number): AuthoredEntityHandle | null;
        static require(index: number): SceneEntity;
        /** Canonical current Pawn, provided by native PlayerController. */
        static findPawn(): SceneEntity | null;
        /** Compatibility alias for findPawn(), not a serialized player flag. */
        static findPlayer(): SceneEntity | null;
        static nearby(center: Vector3, radius: number, maxResults?: number): SceneEntity[];
        static moveStatic(index: number, position: Vector3): void;
        static rotateStatic(index: number, eulerDegrees: Vector3): void;
        static setColor(index: number, rgb: number): void;
        /** Presentation-only: one persistent skinned entity across camera modes. */
        static setVisualMode(index: number,
            mode: "world" | "first_person_arms" | "first_person_body",
            settings?: { forward?: number; drop?: number; armPitch?: number; right?: number;
                ads?: boolean; recoilBack?: number; recoilArm?: number; weaponReload?: boolean }): void;
        /** Attach a visual Entity to a named animated skeletal joint in the active frame. */
        static attachToBone(childIndex: number, parentIndex: number,
            bone: string, offset?: Vector3, rotation?: Vector3,
            alignment?: "socket" | "camera_forward"): void;
        /** Transform a weapon-local point by the last rendered skeletal attachment.
         *  Null means the socket has not been evaluated; no camera fallback. */
        static attachmentPoint(childIndex: number, localPoint: Vector3): Vector3 | null;
        /** Remove the runtime bone constraint without destroying the child. */
        static detachFromBone(childIndex: number): void;
        /** Animate native YDD/YDR geometry using an original YCD clip. */
        /** Opt in an existing skinned entity to native AnimationGraph/BlendSpace. */
        static setAnimationGraph(index:number, graphReference:string):void;
        /** Set a real-valued graph axis, e.g. localX/localZ in m/s. */
        static setAnimationGraphParameter(index:number,parameter:string,value:number):void;
        static playAnimation(index: number, clipReference: string, playbackRate?: number): void;
        /** Apply a world-space neck/head direction, or release it with null. */
        static setLookDirection(index:number,direction:Vector3|null,weight?:number):boolean;
        /** Remove the runtime animation override, preserving authored data. */
        static stopAnimation(index: number): void;
    }

    export interface PhysicsHit {
        /** Jolt PhysicsSurface ABI 1: 0 unknown; 1 dirt; 2 grass;
         * 3 metal; 4 mud; 5 snow; 6 stone; 7 water; 8 wood. */
        materialId?: number;
        triangleIndex?: number;
        /** Actual collision contact normal, not the opposite shot ray. */
        normal?: Vector3;
        index: number;
        fraction: number;
    }

    export class Collision {
        static raycast(from:Vector3,to:Vector3,ignoreIndex?:number):PhysicsHit|null;
        static sweepSphere(from:Vector3,to:Vector3,radius?:number,ignoreIndex?:number):PhysicsHit|null;
        static lineOfSight(from:Vector3,to:Vector3,
            options?:{radius?:number;ignoreIndex?:number}):boolean;
        /** Returns sphere center at contact, not actual collider contact. */
        static traceSphere(from:Vector3,to:Vector3,radius?:number,ignoreIndex?:number):
            Readonly<{hit:PhysicsHit;point:Vector3}>|null;
    }
    export type ImpactSurface = "unknown" | "metal" | "concrete" |
        "wood" | "soil" | "glass" | "organic";
    export interface ParticleEmission {
        position:Vector3;
        direction?:Vector3;
        scale?:number;
        /** Required for weapon.impact; provided by authoritative collision. */
        normal?:Vector3;
        /** Required for weapon.tracer; endpoint from authoritative shot ray. */
        end?:Vector3;
        surface?:ImpactSurface;
    }
    export interface VFXParticleStats {
        readonly backend:string; readonly particles:number; readonly decals:number;
    }
    /** Shared skeletal visual controller for an authored Scene V3 child mesh. */
    export class PlayerCharacterVisual extends Script {
        /** Existing authored visual or owned prefab root; null while unavailable. */
        readonly holder:EntityRootHandle|null;
    }
    /** Type-only shape of VFX.explosions; use the VFX namespace at runtime. */
    export interface VFXExplosions {
        emit(options:{position:Vector3;radius?:number;intensity?:number}):boolean;
    }
    /** Type-only shape of VFX.fire. */
    export interface VFXFire {
        start(options:{
            position:Vector3;radius?:number;lifetime?:number}):number;
        stop(handle:number):boolean;
    }
    /** Type-only shape of VFX.weather. */
    export interface VFXWeather {
        configure(options?:{
            type?:"clear"|"rain"|"snow";intensity?:number}):boolean;
        state():Readonly<{type:"clear"|"rain"|"snow";intensity:number}>;
    }
    /** Type-only shape of VFX.decals. */
    export interface VFXDecals {
        add(options:{position:Vector3;normal:Vector3;width?:number;
            height?:number;lifetime?:number;materialId?:number}):number;
        remove(handle:number):boolean;
    }
    /** Type-only shape of VFX.particles. */
    export interface VFXParticles {
        stats():Readonly<VFXParticleStats>;
    }
    export class VFX {
        static readonly explosions:VFXExplosions;
        static readonly fire:VFXFire;
        static readonly weather:VFXWeather;
        static readonly decals:VFXDecals;
        static readonly particles:VFXParticles;
    }
    export class Particles {
        static available(effect?:string):boolean;
        static emit(effect:string,options:ParticleEmission):boolean;
        static tryEmit(effect:string,options?:ParticleEmission):boolean;
    }
    export interface PhysicsContactEvent {
        readonly first:number;
        readonly second:number;
        readonly phase:number;
        readonly response:number;
    }
    export interface RagdollState {
        readonly requested:boolean;
        readonly active:boolean;
        readonly getupRequested:boolean;
    }
    export class Physics {
        /** Requests native Jolt physical control handoff for local Player Pawn. */
        static startRagdoll(entityId:number):boolean;
        /** Requests a get-up; remains in ragdoll until authored YCD exists. */
        static getUpRagdoll(entityId:number):boolean;
        static ragdollState(entityId:number):Readonly<RagdollState>;
        static raycast(from: Vector3, to: Vector3, ignoreIndex?: number): PhysicsHit | null;
        /** Native channel-aware sweep; throws EngineCapabilityError if unsupported. */
        static sweepSphereChannel(from:Vector3,to:Vector3,radius:number,
            channel:string,ignoreIndex?:number):PhysicsHit | null;
        static sweepSphere(from: Vector3, to: Vector3,
            radius: number, ignoreIndex?: number): PhysicsHit | null;
        static applyImpulse(index: number, impulse: Vector3): void;
        /** Jolt/compatible provider optional body friction and bounce coefficients. */
        static setBodyMaterial(index:number,material?:{
            friction?:number;restitution?:number}):boolean;
        /** Drains physics contacts: -1 is native ground, 0=Begin/1=End. */
        /** Subscribe to a single globally-drained native contact stream. */
        static onContacts(callback:(events:readonly PhysicsContactEvent[],
            dt:number)=>void):()=>boolean;
        static contacts():readonly PhysicsContactEvent[];
        static readonly contactEpoch:number;
        static resetContacts():void;
        /** Legacy manual poll; reads snapshot while dispatcher is subscribed. */
        static pollContacts(max?:number):ReadonlyArray<PhysicsContactEvent>;
    }

    /** Physics-authoritative two-stage shot: camera target followed by an
     *  actual muzzle-origin sweep. Used by any project-defined firearm. */
    export class WeaponBallistics {
        static solve(options: {
            weaponIndex: number;
            muzzleLocal: Vector3;
            /** Ejection port; if absent, no physical casing origin is assumed. */
            ejectionLocal?: Vector3;
            barrelAxisLocal?: Vector3;
            /** auto: sight for first-person hip fire and ADS; barrel for other modes. */
            mode?: "auto" | "sight" | "barrel";
            eye?: Vector3;
            aimDirection?: Vector3;
            range: number;
            radius: number;
            adsRadius?: number;
            aimRadius?: number;
            ignoreIndex?: number;
            /** Optional deterministic muzzle dispersion; 0 preserves exact aim. */
            spreadDegrees?: number;
            shotSerial?: number;
        }): {
            muzzle: Vector3;
            aimPoint: Vector3;
            /** Muzzle-origin shot direction converging on the camera target in FPS. */
            direction: Vector3;
            /** Actual current barrel orientation from the weapon transform. */
            barrelDirection: Vector3;
            mode: "sight" | "barrel";
            casing: {origin: Vector3;right: Vector3;up: Vector3} | null;
            effects: {
                flash: {origin: Vector3;direction: Vector3};
                smoke: {origin: Vector3;direction: Vector3};
                casing: {origin: Vector3;right: Vector3;up: Vector3} | null;
            };
            hit: PhysicsHit | null;
            blocked: boolean;
            spreadDegrees:number;shotSerial:number;
            cameraRay: {from: Vector3;to: Vector3};
            shotRay: {from: Vector3;to: Vector3};
        } | null;
        /** Damage falloff only; armor and health remain gameplay-owned. */
        static impact(options: {
            shot:{hit:PhysicsHit;shotRay:{from:Vector3;to:Vector3}};
            damage?:number;minimumDamage?:number;
            damageFalloffStart?:number|null;damageFalloffEnd?:number|null;
        }):Readonly<{damage:number;distance:number;falloff:number;
            baseDamage:number;minimumDamage:number}>;
    }

    /** Opt-in actor hit points/armor keyed by stable scene entity ID. */
    export interface WeaponDamageState {
        readonly id:string;readonly index:number;
        readonly health:number;readonly maxHealth:number;
        readonly armor:number;readonly maxArmor:number;
        readonly absorption:number;readonly team:string|null;
        readonly invulnerable:boolean;readonly dead:boolean;
    }
    export class WeaponDamage {
        static register(options:{
            id:string;index:number;health?:number;maxHealth?:number;
            armor?:number;maxArmor?:number;absorption?:number;
            team?:string|null;invulnerable?:boolean;
            onDamage?:(event:unknown)=>void;
            onDeath?:(event:unknown)=>void;
        }):WeaponDamageState;
        static unregister(id:string):boolean;
        static clear():void;
        static state(id:string):WeaponDamageState|null;
        static targets():readonly WeaponDamageState[];
        static apply(options:{
            targetIndex:number;damage:number;sourceId?:string|null;
            bypassArmor?:number;friendlyFire?:boolean;shotId?:string|null;
        }):Readonly<{applied:boolean;reason?:string;damage?:number;
            armorDamage?:number;healthDamage?:number;killed?:boolean;
            target:WeaponDamageState}>|null;
        static restore(options:{id:string;health:number;armor:number}):
            WeaponDamageState;
    }
    export class WeaponExplosions {
        static detonate(options:{
            position:Vector3;radius:number;damage:number;
            minimumDamage?:number;sourceId?:string|null;shotId?:string|null;
            bypassArmor?:number;impulse?:number;
            occlusion?:boolean;emitVfx?:boolean;
        }):Readonly<{position:Vector3;radius:number;hits:readonly {
            id:string;distance:number;damage:number;
            healthDamage:number;armorDamage:number;killed:boolean;}[]}>;
    }

    export interface WeaponLaserTrace {
        origin:Vector3;direction:Vector3;position:Vector3;
        normal:Vector3|null;distance:number;
        hitIndex:number;hasHit:boolean;
    }
    export interface WeaponAccessoryProvider {
        clear(key:string):void;
        laser?(request:{key:string;ownerId:string;weaponIndex:number;
            slot:string;config:object;pose:WeaponLaserTrace}):void;
        flashlight?(request:unknown):void;
        optic?(request:unknown):void;
        thermal?(request:unknown):void;
    }
    export class WeaponAccessories {
        static supports(kind:"laser"|"flashlight"|"optic"|"thermal"):boolean;
        static provide(provider:WeaponAccessoryProvider):
            Readonly<{dispose():boolean}>;
        static traceLaser(options:{weaponIndex:number;originLocal?:Vector3;
            directionLocal?:Vector3;range?:number;
            ignoreIndex?:number}):WeaponLaserTrace|null;
        static update(options:{ownerId:string;weaponIndex:number;
            components:readonly {slot:string;id:string;active:boolean}[];
            ignoreIndex?:number}):
            Readonly<{supported:boolean;updated:number}>;
        static release(ownerId:string):void;
    }

    /** Shared runtime service for every firearm; particles are short-lived,
     *  casing prefabs are real Jolt bodies without a despawn timer. */
    export interface WeaponRecoil {
        amplitude?: number; duration?: number;
        pitchRadians?: number; yawRadians?: number; recoverySeconds?: number;
        /** Physical viewmodel snap along sight line, metres. */
        weaponBackMeters?: number;
        /** Additive arm/elbow impulse, normalized 0..1. */
        armImpulse?: number;
        snapSeconds?: number; accentSeconds?: number;
        settleSeconds?: number; aftershock?: number;
    }
    /** Optional ADS-specific camera kick; keeps weapon profiles data-driven. */
    export interface WeaponRecoilProfile extends WeaponRecoil {
        aimDownSights?: WeaponRecoil;
        shotPattern?: Array<{pitchScale:number;yawScale:number}>;
        patternYawRadians?: number;
    }
    export class WeaponEffects {
        /** Normalize contact material metadata. Water returns null to suppress dry impacts. */
        static surfaceFromHit(hit?:Readonly<Partial<PhysicsHit> & {
            surface?:string;
        }>|null):ImpactSurface|null;
        /** Resolve a native weapon-local casing port, falling back behind
         *  the muzzle when a firearm omits authored ejectionLocal metadata.
         *  Returns null only for explicit emitCasing:false. */
        static resolveEjectionLocal(profile: {
            muzzleLocal?:Vector3; ejectionLocal?:Vector3 | null;
            barrelAxisLocal?:Vector3; emitCasing?:boolean;
        }): Readonly<Vector3> | null;
        /** Process real rigid-body collision events and play shell NAC cues. */
        static update(dt:number):void;
        static advanceMotion(dt:number): Readonly<{backMeters:number;armImpulse:number;active:boolean}>;
        static viewMotion(): Readonly<{backMeters:number;armImpulse:number;active:boolean}>;
        static resetMotion():void;
        static kick(options?: WeaponRecoil): Readonly<{shake:boolean;rotation:boolean}>;
        static fire(options: {
            shot: {
                muzzle: Vector3;
                barrelDirection: Vector3;
                casing: {origin: Vector3;right: Vector3;up: Vector3} | null;
            };
            casingType?: "pistol" | "rifle";
            casingPrefab?: string | null;
            shellImpulse?: number;
            casingAudio?: string | null;
            casingMaterial?: {friction?:number;restitution?:number};
            emitCasing?: boolean;
            /** Suppress ordinary muzzle flash without suppressing tracer/impact. */
            emitMuzzleFlash?: boolean;
            recoil?: WeaponRecoil | null;
        }): Readonly<{
            particles: boolean;
            casing: {readonly root: Entity;readonly alive: boolean} | null;
            serial: number;
            casingFailed: boolean;
        }>;
        static stats(): Readonly<{
            shots:number;casingsSpawned:number;casingFailures:number;trackedShells:number;
            contactSounds:number;rollSounds:number}>;
    }

    export interface WeaponProfile {
        enabled: boolean; prefab: string; displayName?: string;
        grip?: {bone:string;offset?:Vector3;rotation?:Vector3;
            firstPersonRotation?:Vector3;
            /** Original source-keyed two-hand pose: use wrist socket for FPS hip-fire. */
            originalSourcePose?:boolean;
            aimDownSights?:{
                forward?:number;drop?:number;right?:number;armPitch?:number;
            }};
        muzzleLocal: Vector3;
        /** Optional chamber port; NorthStar computes one if omitted. */
        ejectionLocal?: Vector3; barrelAxisLocal?:Vector3;
        magazineSize:number;reserveAmmo:number;roundsPerSecond:number;
        reloadSeconds:number;range:number;sweepRadius:number;aimSweepRadius?:number;
        /** Optional gameplay stats; health application stays in the game. */
        damage?:number;minimumDamage?:number;
        damageFalloffStart?:number;damageFalloffEnd?:number;
        /** Maximum deterministic muzzle cone (degrees), 0 = exact shot. */
        accuracyDegrees?:number;aimAccuracyDegrees?:number;
        fireMode?:"semi"|"auto"|"burst";burstSize?:number;
        /** Optional pause between completed burst groups (seconds). */
        burstCooldownSeconds?:number;
        /** Timer legacy or authored YCD magazine_inserted notification. */
        reloadCommit?:"timer"|"notify";
        fireCue?:string;fireGainScale?:number;
        emitMuzzleFlash?:boolean;
        initialAmmo?:number;recoil?:WeaponRecoilProfile;
        animations?: {dictionary:string;idle?:string;fire?:string;reload?:string;empty?:string};
        audio?: string;casingType?:"pistol"|"rifle";casingPrefab?:string;
        /** Defaults true for firearms; false for caseless/energy/projectile weapons. */
        emitCasing?: boolean; shellImpulse?:number;fireGain?:number;
        casingAudio?:string;
        casingMaterial?:{friction?:number;restitution?:number};
        hudAsset?:string;hudLayer?:string;impactImpulse?:number;fireAnimationSeconds?:number;
        /** For unheld or AI-owned weapons, this is the spawn anchor in world metres. */
        position?:Vector3;
        cameraRecoil?:boolean;
        controlHint?:string;
        ammoType?:string;projectileType?:string;worldPrefab?:string;
        priority?:number;effectiveRange?:number;tags?:string[];
    }
    /** Authoritative definition; runtime controller owns all actual shots. */
    export interface WeaponComponentDefinition {
        slot:string;
        allowedWeapons?:readonly string[];
        visualPrefab?:string;worldPrefab?:string;socket?:string;
        offset?:Vector3;rotation?:Vector3;
        /** Native provider handled (renderer must explicitly implement it). */
        effect?:{kind:"laser"|"flashlight"|"optic"|"thermal";
            originLocal?:Vector3;directionLocal?:Vector3;range?:number};
        /** NAC clip and effect scalars, e.g. optional suppressor. */
        fireCue?:string;fireGainScale?:number;emitMuzzleFlash?:boolean;
        modifiers?:Partial<Pick<WeaponProfile,
            "magazineSize"|"roundsPerSecond"|"reloadSeconds"|
            "range"|"sweepRadius"|"aimSweepRadius"|"damage"|
            "minimumDamage"|"damageFalloffStart"|"damageFalloffEnd"|
            "accuracyDegrees"|"aimAccuracyDegrees"|
            "burstCooldownSeconds">>;
    }
    export type WeaponDefinition = Omit<WeaponProfile,"enabled"|"reserveAmmo"> & {
        reserveAmmo?:number; enabled?:boolean; burstSize?:number;
    };
    export interface WeaponInventoryState {
        readonly id:string;readonly definitionId:string;
        readonly ammoType:string|null;
        readonly ammo:number;readonly reserveAmmo:number;
        readonly equipped:boolean;
        readonly components:ReadonlyArray<Readonly<{
            slot:string;id:string;active:boolean;tint:number
        }>>;
    }
    export interface WeaponInventoryOptions {
        holder?:(()=>WeaponHolder|null|undefined)|null;
        controls?:(()=>{trigger:boolean;reload:boolean})|null;
        aim?:(()=>{eye?:Vector3;direction?:Vector3;mode?:"auto"|"sight"|"barrel"})|null;
        onHit?:((event:unknown)=>void)|null;
        playerDriven?:boolean;ownerId?:string;inventory?:PlayerInventory|null;
    }
    export interface WeaponInventorySnapshot {
        readonly schemaVersion:2;readonly ownerId:string;
        readonly revision:number;readonly selected:string|null;
        readonly serial:number;
        readonly ammoPools:readonly {readonly type:string;readonly amount:number}[];
        readonly items:readonly {readonly id:string;readonly definitionId:string;
            readonly ammo:number;readonly reserveAmmo:number;
            readonly components:readonly {slot:string;id:string;
                active:boolean;tint:number}[]}[];
    }
    export class WeaponInventory {
        constructor(options?:WeaponInventoryOptions);
        readonly equipped:string|null;
        readonly controller:WeaponController|null;
        readonly disposed:boolean;
        readonly revision:number;readonly ownerId:string;
        readonly inventory:PlayerInventory;
        ammo(type:string):number;
        takeAmmo(type:string,count:number):boolean;
        addAmmo(type:string,count:number):number;
        list():readonly WeaponInventoryState[];
        has(id:string):boolean;
        state(id?:string|null):WeaponInventoryState|null;
        /** Immutable combined characteristics, including active components. */
        stats(id?:string|null):Readonly<Partial<WeaponProfile>>|null;
        give(id:string,initial?:{ammo?:number|null;reserveAmmo?:number|null;
            instanceId?:string|null}):WeaponInventoryState;
        take(id:string):boolean;
        equip(id:string):WeaponController;
        unequip():boolean;
        install(id:string,componentId:string,options?:{active?:boolean;tint?:number}):WeaponInventoryState;
        removeComponent(id:string,slot:string):boolean;
        /** Runtime activation, with stat and visual rollback on failure. */
        setComponentActive(id:string,slot:string,active:boolean):
            WeaponInventoryState|false;
        fire():boolean;
        reload():boolean;
        cancelReload():boolean;
        notifyAnimation(name:"magazine_inserted"):boolean;
        update(deltaSeconds:number):void;
        recommend(query?:{distance?:number;preferredTags?:string[];
            allowUnloaded?:boolean}):Readonly<{id:string;definitionId:string;
            score:number;ammo:number;reserveAmmo:number}>|null;
        equipBest(query?:{distance?:number;preferredTags?:string[];
            allowUnloaded?:boolean}):WeaponController|null;
        drop(id:string,position:Vector3):PrefabInstance;
        saveState():Readonly<WeaponInventorySnapshot>;
        loadState(snapshot:WeaponInventorySnapshot):string|boolean|null;
        on(event:"added"|"removed"|"equipped"|"unequipped"|"ammo"|
            "fired"|"hit"|"reload"|"reloadCommit"|"reloadCancelled"|"reloaded"|"component"|
            "ammoPool"|"restored"|"dropped",
            callback:(event:Readonly<Record<string,unknown>>)=>void):()=>boolean;
        dispose():boolean;
    }
    /** Canonical shared definitions/components, independent of renderer provider. */
    export class Weapon {
        static register(id:string,definition:WeaponDefinition):Readonly<WeaponDefinition>;
        static unregister(id:string):boolean;
        static get(id:string):Readonly<WeaponDefinition>|null;
        static catalog():readonly string[];
        static registerComponent(id:string,definition:WeaponComponentDefinition):
            Readonly<WeaponComponentDefinition>;
        static unregisterComponent(id:string):boolean;
        static component(id:string):Readonly<WeaponComponentDefinition>|null;
        static components():readonly string[];
        static createInventory(options?:WeaponInventoryOptions):WeaponInventory;
        static registerAmmoType(id:string,definition?:{capacity?:number;
            kind?:"standard"|"armor_piercing"|"tracer"|"explosive"|"incendiary"}):
            Readonly<{id:string;capacity:number;kind:string}>;
        static unregisterAmmoType(id:string):boolean;
        static ammoType(id:string):Readonly<{id:string;capacity:number;kind:string}>|null;
        static ammoTypes():readonly string[];
        static connectReplication(options:WeaponReplicationOptions):WeaponReplication;
    }
    export interface WeaponProjectileArchetype {
        readonly id:string;
        readonly kind:"ballistic"|"explosive"|"thrown";
        readonly speed:number;readonly gravity:number;
        readonly lifetime:number;readonly radius:number;readonly damage:number;
        /** Contact-driven native blast; 0 preserves legacy projectile behavior. */
        readonly blastRadius:number;readonly blastImpulse:number;
        readonly minimumDamage:number;
    }
    export interface WeaponProjectileProvider {
        supports?(kind:string,id:string):boolean;
        spawn(request:{readonly archetype:WeaponProjectileArchetype;
            readonly weaponIndex:number;readonly ownerIndex:number;
            readonly origin:Vector3;readonly direction:Vector3}):unknown;
        /** Mandatory for contact-detonating blastRadius > 0 archetypes. */
        despawn?(sceneIndex:number):boolean;
    }
    export class WeaponProjectiles {
        static register(id:string,definition?:Partial<Omit<WeaponProjectileArchetype,"id">>):
            WeaponProjectileArchetype;
        static get(id:string):WeaponProjectileArchetype|null;
        static list():readonly string[];
        static unregister(id:string):boolean;
        static provide(provider:WeaponProjectileProvider):Readonly<{dispose():boolean}>;
        static available(id:string):boolean;
        static launch(request:{type:string;weaponIndex:number;
            muzzleLocal:Vector3;barrelAxisLocal?:Vector3;
            ejectionLocal?:Vector3|null;ownerIndex?:number;
            aimDirection?:Vector3|null}):unknown;
    }
    export interface WeaponStateTransport {
        publish(channel:string,packet:string):void;
        subscribe(channel:string,receiver:(packet:string)=>void):()=>void;
    }
    export interface WeaponReplicationOptions {
        inventory:WeaponInventory;transport:WeaponStateTransport;
        role?:"authority"|"replica";channel?:string;
    }
    export class WeaponReplication {
        constructor(options:WeaponReplicationOptions);
        readonly role:"authority"|"replica";
        readonly pendingRevision:number|null;
        readonly lastReceivedRevision:number;
        readonly disposed:boolean;
        publish():boolean;
        receive(packet:string):boolean;
        apply():string|boolean;
        dispose():boolean;
    }
    export type WeaponHolder = Entity | AuthoredEntityHandle | EntityRootHandle;
    export class WeaponController extends Script {
        /** Currently equipped player-driven controller, or null. */
        static readonly activePlayer:WeaponController|null;
        constructor(options?: {
            profile?: (()=>WeaponProfile|null|undefined)|null;
            playerDriven?:boolean|null;
            holder?: (()=>WeaponHolder|null|undefined)|null;
            /** Explicit input source for NPC/AI, no keyboard read is performed. */
            controls?: (()=>{trigger:boolean;reload:boolean})|null;
            aim?: (()=>{eye?:Vector3;direction?:Vector3;mode?:"auto"|"sight"|"barrel"})|null;
            onHit?: ((event:{hit:PhysicsHit;shot:unknown;target:SceneEntity|null;
                      weapon:WeaponController;damage:number;distance:number|null;
                      impact:Readonly<{damage:number;distance:number;
                          falloff:number;baseDamage:number;
                          minimumDamage:number}>|null})=>void)|null;
        });
        readonly equipped:boolean;readonly ammo:number;readonly reserveAmmo:number;
        readonly reloading:boolean;readonly status:string;readonly weaponIndex:number;
        reload():boolean;
        /** Recompute live weapon stats/ammo without destroying its prefab. */
        reconfigure(profile:WeaponProfile):boolean;
        cancelReload():boolean;
        notifyAnimation(name:"magazine_inserted"):boolean;
        /** Explicit scripted shot with shared physics, VFX and ammunition. */
        fire():boolean;
    }
    export class Session {
        static pause(paused: boolean): void;
        static quit(): void;
        static restart(): void;
        /** Currently loaded project-relative scene path. */
        static scene(): string;
        /** Deferred transition to a project-owned .nscn scene. */
        static loadScene(path: string): boolean;
    }

    export type UiValue = string | number | boolean;
    /** Native document properties; custom project/provider keys remain valid. */
    export interface UiProperties {
        x?: number; y?: number; width?: number; height?: number;
        padding?: number; gap?: number; radius?: number;
        color?: string; background?: string; border?: string;
        text?: string; source?: string; opacity?: number;
        font_scale?: number; font?: string;
        visible?: boolean; enabled?: boolean; primary?: boolean;
        position?: string; fit?: string;
        [name: string]: UiValue | undefined;
    }
    export type UiEventName = "click" | "change" | "focus" | "blur" |
                              "key" | "pointer" | "press";
    /** Data-only scene-independent UI descriptor. No JSON or native handles. */
    export interface UiDeclaration {
        id: string;
        type: "panel" | "text" | "button" | "image" | "input";
        props?: UiProperties;
        text?: string;
        caption?: string;
        source?: string;
        parent?: string;
        children?: UiDeclaration[];
        events?: Partial<Record<UiEventName,(event:UiEvent)=>void>>;
    }
    export interface UiDocument {
        nodes: UiDeclaration[];
    }
    export interface UiNode { id: string; type: UiDeclaration["type"];
        parent?: string; props?: Record<string, UiValue>; }
    /** Scoped authoring helper: child IDs inherit the group's parent. */
    export interface UIGroup {
        panel(id: string, props?: Record<string,string | number | boolean>): this;
        text(id: string, content: string, props?: Record<string,string | number | boolean>): this;
        button(id: string, caption: string, props?: Record<string,string | number | boolean>): this;
        image(id: string, source: string, props?: Record<string,string | number | boolean>): this;
        input(id: string, props?: Record<string,string | number | boolean>): this;
        progress(id: string, fraction: number, props?: Record<string,string | number | boolean>): this;
        group(id: string, props: Record<string,string | number | boolean>, build: (children:UIGroup)=>void): this;
    }
    export interface UiEvent { id: string; name: string; kind: number; value: string | number | boolean | null; }
    export interface WorldUiOptions {
        layer?: string; width?: number; height?: number;
        worldWidth?: number; worldHeight?: number;
    }
    export interface UIRoot { readonly name: string; readonly mounted: boolean;
        readonly target: "screen" | "world";
        readonly size: number;
        has(id: string): boolean;
        snapshot(): UiNode[];
        /** Atomically reconcile a typed nested tree without duplicate GPU uploads. */
        render(
            document: UiDeclaration | UiDeclaration[] | UiDocument,
            options?: {preserveRuntimeOverrides?: boolean}
        ): this;
        on(id: string, event: UiEventName, callback: (event:UiEvent)=>void): this;
        onClick(id: string, callback: (event:UiEvent)=>void): this;
        onPointer(id: string, callback: (event:UiEvent)=>void): this;
        onPress(id: string, callback: (event:UiEvent)=>void): this;
        onChange(id: string, callback: (event:UiEvent)=>void): this;
        off(id: string, event: string, callback: (event:UiEvent)=>void): this;
        group(id: string, props?: Record<string,string | number | boolean>, build?: ((children:UIGroup)=>void) | null, parent?: string): this;
        panel(id: string, props?: Record<string,string | number | boolean>, parent?: string): this;
        text(id: string, content: string, props?: Record<string,string | number | boolean>, parent?: string): this;
        button(id: string, caption: string, props?: Record<string,string | number | boolean>, parent?: string): this;
        image(id: string, source: string, props?: Record<string,string | number | boolean>, parent?: string): this;
        input(id: string, props?: Record<string,string | number | boolean>, parent?: string): this;
        progress(id: string, fraction: number, props?: Record<string,string | number | boolean>, parent?: string): this;
        set(id: string, props: Record<string,string | number | boolean>): this;
        batch(callback: (root: this) => void): this;
        remove(id: string): this; clear(): this;
        mount(): this; unmount(): this; dispose(): void;
        setTransient(id: string, changes: Record<string, string | boolean | number>): this;
        setText(id: string, text: string): this; setProgress(id: string, fraction: number): this; }
    /** Constructor contract for the registered root authoring implementation. */
    export interface UIRootConstructor {
        new (layer?:string,options?:WorldUiOptions & {
            entityId?:string;target?:"screen"|"world";
        }):UIRoot;
    }
    /** V8-controlled per-DOM-element GPU material, using CEF layout geometry. */
    export interface UiShaderMaterialDefinition {
        id:string;
        effect?:"none"|"glow"|"scan"|"phosphor";
        strength?:number;
        radius?:number;
        tint?:string;
        opacity?:number;
    }
    export interface UiShaderMaterialBinding {
        readonly count:number;
        set(id:string,values:Partial<Omit<UiShaderMaterialDefinition,"id">>):this;
        dispose():void;
    }
    /** Compatibility spelling of the same GPU material binding shape. */
    export type UIShaderMaterialBinding = UiShaderMaterialBinding;
    export class UI {
        /** Register the root authoring implementation once, before creating roots. */
        static registerRoot(RootType:UIRootConstructor):void;
        /** @internal Called by UIRoot.dispose() to remove asset tracking. */
        static releaseAssetRoot(root:UIRoot):boolean;
        /** Binds CEF layout rectangles to Vulkan UI shader material uniforms. */
        static bindShaderMaterials(root:UIRoot,panelId:string,
            definitions:readonly UiShaderMaterialDefinition[]):Readonly<UiShaderMaterialBinding>;
        static viewportSize(): {width: number; height: number} | null;
        static setTitle(title: string): void;
        static createRoot(layer?: string): UIRoot;
        static createSurface(entityId: string | number, options?: WorldUiOptions): UIRoot;
        /** HTML5/CSS3 via optional engine.ui CEF provider; native UI is still available. */
        static loadHtmlAsset(path: string, options?: {
            layer?:string; css?:string|false; width?:number; height?:number;
            responsive?:boolean; captureInput?:boolean;
            /** Project VFS Vulkan fragment SPIR-V for HTML UI. */
            shaderSpirv?:string;
        }): UIRoot;
        /** Poll local HTML/CSS source edits in development. */
        static reloadChangedHtmlAssets(): number;
        /** Resize auto-sized HTML roots after a Player/PIE viewport change. */
        static resizeHtmlAssets(viewport: {width:number;height:number}): number;
        /** Create an editable UI root from a .nui asset mounted by the shared/project VFS. */
        static loadAsset(path: string, options?: WorldUiOptions & {entityId?: string | number}): UIRoot;
        /** Manually check loaded .nui files and update live roots; automatically polled in development. */
        static reloadChangedAssets(): number;
        /** Advance .nui numeric animation tracks by one frame delta (seconds). */
        static advanceAnimations(dt: number): void;
        static playAssetAnimation(root: UIRoot, name: string): boolean;
        static hasSurface(entityId: string | number): boolean;
        static mountSurface(entityId: string | number, layer: string, elements: UiNode[], options?: WorldUiOptions): void;
        static unmountSurface(entityId: string | number): void;
        static hasLayer(layer: string): boolean;
        static mount(layer: string, elements: UiNode[]): void;
        /** Compatibility convenience for mount("default", elements). */
        static render(elements:UiNode[]):ReturnType<typeof UI.mount>;
        static unmount(layer: string): void;
        static clear(): void;
    }

    export interface VehiclePose {
        index: number; x: number; y: number; z: number;
        heading: number; speed: number; waypointActive: boolean;
    }
    export interface VehicleMotion {
        forwardSpeed: number; lateralSpeed: number; yawRate: number;
        longitudinalSlip: number; lateralSlip: number;
        distance: number; groundedWheels: number;
    }
    export interface VehiclePowertrainState {
        /** -1 = reverse, 0 = neutral, 1..8 = forward ratio. */
        gear: number;
        /** Engine revolutions per minute. */
        rpm: number;
        torqueNm: number;
        wheelForceN: number;
        shiftingSeconds: number;
    }
    /** Provider-neutral engine.vehicle API. Dynamics and cab geometry are
     * configured with project-owned .nvehicle XML, never in game scripts. */
    export interface VehicleControls {throttle?:number;steer?:number;brake?:number}
    export interface VehicleDestination {x:number;z:number;speed:number;radius?:number}
    export interface VehicleHandle {
        readonly index:number;readonly state:VehiclePose;readonly motion:VehicleMotion;
        readonly powertrain:VehiclePowertrainState;
        drive(options:VehicleControls):boolean;
        navigate(destination:VehicleDestination):boolean;
        selectGear(gear:number):boolean;stop():boolean;detach():boolean;
    }
    export interface VehicleDoorState {
        fraction:number;
        [field:string]:number|boolean;
    }
    export class Vehicle {
        static available():boolean;
        static handle(index:number):VehicleHandle;
        static drive(index:number,options:VehicleControls):boolean;
        static navigate(index:number,destination:VehicleDestination):boolean;
        static attach(index:number,wheelbase:number,maxSpeed:number):boolean;
        static configureRig(index:number,path:string):boolean;
        static controls(index:number,throttle:number,steering:number,brake:number):boolean;
        static waypoint(index:number,x:number,z:number,speed:number,radius?:number):boolean;
        /** Route along an authored XML road network. */
        static loadRoadGraph(path:string):boolean;
        static routeTo(index:number,destination:VehicleDestination):boolean;
        static configureSignal(id:number,timing?:{green?:number;yellow?:number;
            red?:number;offset?:number}):boolean;
        static setSignal(id:number,color:"red"|"yellow"|"green"|"auto"):boolean;
        static signalState(id:number):unknown;
        static signalIdForEntity(index:number):number;
        static state(index:number):VehiclePose;
        static motion(index:number):VehicleMotion;
        static powertrainState(index:number):VehiclePowertrainState;
        static selectGear(index:number,gear:number):boolean;
        static wheelState(index:number,wheel:number):Record<string,number|boolean>;
        static wheelPose(index:number,wheel:number):Record<string,number|boolean>;
        static wheelCount(index:number):number;
        static seatCount(index:number):number;
        static seatMotion(index:number,seat:number):Record<string,number|boolean>;
        static seatState(index:number,seat:number):Record<string,number|boolean>;
        static driverSeat(index:number):number;
        static enterDriver(index:number,pawnId?:string|number):number;
        static exitDriver(index:number,pawnId?:string|number):boolean;
        static exitSeat(index:number,seat:number,pawnId:string|number,
            location:Vector3):boolean;
        static occupy(index:number,seat:number,entityId:number):boolean;
        static release(index:number,seat:number,entityId:number):boolean;
        static damageState(index:number):unknown;
        static applyImpact(index:number,energyJoules:number):unknown;
        static repair(index:number):boolean;
        static setDoor(index:number,door:number,open:boolean):boolean;
        static doorCount(index:number):number;
        static doorState(index:number,door:number):VehicleDoorState;
        static detach(index:number):boolean;
        static provider():string;
        static count():number;
    }

    /** Shared creation and acquisition facade: existing native providers only. */
    /** A concrete script constructor. Factory always supplies one options object. */
    export type ScriptConstructor<T extends Script = Script> = new (options:any)=>T;
    /** Constructor-owned options, including required project-specific fields. */
    export type ScriptOptions<T extends ScriptConstructor> =
        ConstructorParameters<T> extends [] ? Record<string,never> :
        Extract<NonNullable<ConstructorParameters<T>[0]>,object>;
    type FactoryEntityOptions<T> = T extends object ? Omit<T,"entity"> : never;
    /** The factory supplies entity separately and cannot be overridden by options. */
    export type EntityScriptOptions<T extends ScriptConstructor<EntityScript>> =
        FactoryEntityOptions<ScriptOptions<T>>;
    type FactoryOptionsArguments<T> = {} extends T ? [options?:T] : [options:T];
    type FactoryOptionsRequest<T> = {} extends T ? {options?:T} : {options:T};
    export type EngineFactoryBuiltinKind = "entity" | "prefab" | "existing" |
        "vehicle" | "weapon" | "camera" | "character" | "script" | "entityScript";

    export interface EngineFactory {
        entity(descriptor:SpawnOptions):Entity;
        prefab(path:string,options?:{position?:Vector3;collision?:boolean;mass?:number;physics?:"authored"|"visual"}):PrefabInstance;
        existing(name:string,required?:boolean):AuthoredEntityHandle|null;
        vehicle(index:number):VehicleHandle;
        weapon(options?:ConstructorParameters<typeof WeaponController>[0]):WeaponController;
        camera(options?:CameraOptions):CameraViewController;
        character(options?:CharacterOptions):CharacterController;
        script<T extends ScriptConstructor>(Type:T,
            ...options:FactoryOptionsArguments<ScriptOptions<T>>):InstanceType<T>;
        entityScript<T extends ScriptConstructor<EntityScript>>(Type:T,
            entity:Entity | AuthoredEntityHandle,
            ...options:FactoryOptionsArguments<EntityScriptOptions<T>>):InstanceType<T>;
        create(kind:"entity",descriptor:SpawnOptions):Entity;
        create(kind:"prefab",descriptor:string|{path:string;options?:{position?:Vector3;collision?:boolean;mass?:number;physics?:"authored"|"visual"}}):PrefabInstance;
        create(kind:"existing",descriptor:string|{name:string;required?:boolean}):AuthoredEntityHandle|null;
        create(kind:"vehicle",descriptor:number):VehicleHandle;
        create(kind:"weapon",descriptor?:ConstructorParameters<typeof WeaponController>[0]):WeaponController;
        create(kind:"camera",descriptor?:CameraOptions):CameraViewController;
        create(kind:"character",descriptor?:CharacterOptions):CharacterController;
        create<T extends ScriptConstructor>(kind:"script",
            descriptor:{Type:T} & FactoryOptionsRequest<ScriptOptions<T>>):InstanceType<T>;
        create<T extends ScriptConstructor<EntityScript>>(kind:"entityScript",
            descriptor:{Type:T;entity:Entity | AuthoredEntityHandle} &
                FactoryOptionsRequest<EntityScriptOptions<T>>):InstanceType<T>;
        /** Custom recipes and dynamic editor names remain available. Built-in
         * literal names must use their checked descriptor overload above. */
        create<Kind extends string>(
            kind:Kind extends EngineFactoryBuiltinKind ? never : Kind,
            descriptor?:unknown):unknown;
        register(kind:string,creator:(descriptor:unknown,api:EngineAPI)=>unknown):Readonly<{dispose():boolean}>;
        kinds():readonly string[];
    }
    export const Factory:EngineFactory;
    export type PickupPosition = {x:number;y:number;z:number};
    export type PickupReward = Readonly<{kind:string;id:string;count:number}>;
    export type PickupCollected = Readonly<{
        id:string;type:string;collectorId:string;reward:PickupReward;
    }>;
    export type PickupState = Readonly<{
        id:string;type:string;position:Readonly<PickupPosition>;
        phase:"available"|"cooldown"|"collected";
        respawnIn:number;entityId:string|null;
    }>;
    export type PickupDefinition = {
        reward:{kind?:string;id:string;count?:number};
        name?:string;mode?:"touch"|"interact";radius?:number;
        lineOfSight?:boolean;respawnSeconds?:number;
        prefab?:string|null;asset?:string;size?:number;mass?:number;
        color?:number;rotation?:Vector3|null;hint?:string;
    };
    export class PickupInventory {
        constructor(options?:{slots?:number;stackLimit?:number});
        count(item:string):number;
        add(item:string,count?:number):boolean;
        take(item:string,count?:number):boolean;
        list():readonly Readonly<{item:string;count:number}>[];
    }
    export interface PlayerInventoryEntry {
        readonly item:string;readonly id:string;readonly count:number;
        readonly kind:"stack"|"weapon"|"ammo";
        readonly category?:string;readonly definitionId?:string;readonly ammo?:number;
    }
    export class PlayerInventory extends PickupInventory {
        constructor(options?:WeaponInventoryOptions & {slots?:number;stackLimit?:number});
        static forOwner(ownerId:string,options?:WeaponInventoryOptions & {
            slots?:number;stackLimit?:number}):PlayerInventory;
        static releaseOwner(ownerId:string):boolean;
        static registerItem(id:string,definition?:{category?:string;
            maxStack?:number;weight?:number;displayName?:string}):
            Readonly<Record<string,unknown>>;
        static item(id:string):Readonly<Record<string,unknown>>|null;
        static unregisterItem(id:string):boolean;
        readonly ownerId:string;readonly disposed:boolean;readonly revision:number;
        readonly weapons:WeaponInventory;
        /** @internal Weapon equipment binds to its owner's exact inventory storage. */
        _bindWeaponEquipment(adapter:WeaponInventory):void;
        /** @internal Only the currently bound equipment can release its binding. */
        _releaseWeaponEquipment(adapter:WeaponInventory):void;
        readonly stacks:readonly Readonly<{item:string;count:number}>[];
        list():readonly PlayerInventoryEntry[];
        entries():readonly PlayerInventoryEntry[];
        giveWeapon(id:string,options?:{ammo?:number|null;reserveAmmo?:number|null;
            instanceId?:string|null}):WeaponInventoryState;
        equipWeapon(id:string):WeaponController;
        unequipWeapon():boolean;
        weaponState(id?:string):WeaponInventoryState|null;
        onChange(handler:(event:Readonly<Record<string,unknown>>)=>void):()=>boolean;
        saveState():Readonly<Record<string,unknown>>;
        loadState(snapshot:unknown):string|boolean|null;
        dispose():boolean;
    }
    export class PickupSystem extends Script {
        constructor(options?:{
            inventory?:PickupInventory;
            collector?:()=>{id:string;index:number;position:PickupPosition|null;
                alive?:boolean}|null;
            grant?:(reward:PickupReward,event:PickupCollected)=>boolean;
            interactKey?:number|null;
            promptKey?:string;
            spawnRange?:number;
        });
        readonly inventory:PickupInventory;
        readonly focusedId:string|null;
        define(type:string,definition:PickupDefinition):this;
        place(id:string,type:string,position:PickupPosition):PickupState;
        state(id:string):PickupState|null;
        remove(id:string):boolean;
        interact():boolean;
        dispose():boolean;
    }

    export class EngineAPI {
        private constructor();
        readonly Factory:EngineFactory;
        readonly scene:typeof Scene;
        /** Backward-compatible alias of scene. */
        readonly entity:typeof Scene;
        readonly prefab:typeof Prefab;
        readonly vehicle:typeof Vehicle;
        readonly weapon:typeof WeaponController;
        readonly Weapon:typeof Weapon;
        readonly weaponSystem:typeof Weapon;
        readonly weaponProjectiles:typeof WeaponProjectiles;
        readonly weaponDamage:typeof WeaponDamage;
        readonly weaponExplosions:typeof WeaponExplosions;
        readonly weaponAccessories:typeof WeaponAccessories;
        readonly weaponReplication:typeof WeaponReplication;
        readonly ballistics:typeof WeaponBallistics;
        readonly weaponEffects:typeof WeaponEffects;
        readonly pickup:typeof PickupSystem;
        readonly camera:typeof Camera;
        readonly physics:typeof Physics;
        readonly collision:typeof Collision;
        readonly particles:typeof Particles;
        readonly VFX:typeof VFX;
        readonly character:typeof Character;
        readonly player:typeof Player;
        readonly PlayerInventory:typeof PlayerInventory;
        readonly events:typeof Events;
        readonly input:typeof Input;
        readonly audio:typeof Audio;
        readonly audioVoice:typeof AudioVoice;
        readonly ui:typeof UI;
        readonly session:typeof Session;
        readonly logger:typeof Logger;
        readonly ecs:typeof ECS;
        readonly navigation:typeof Navigation;
        readonly time:typeof Time;
        readonly scheduler:typeof Scheduler;
        readonly assets:typeof Assets;
        readonly scripts:typeof Script;
        readonly capabilities:typeof Capabilities;
        readonly CapabilityError:typeof EngineCapabilityError;
        readonly storage:typeof Storage;
        /** All renderer services are grouped under one canonical namespace. */
        readonly render:typeof Render;
        readonly sky:typeof Sky;
    }
    export const API:Readonly<EngineAPI>;
    export const Engine:Readonly<EngineAPI>;

    export class Storage {
        static read(key:string):string | null;
        static write(key:string,value:string):boolean;
    }
    export interface SkyWindSample {
        readonly xMps:number;
        readonly yMps:number;
        readonly zMps:number;
        readonly speedMps:number;
        readonly gustMultiplier:number;
    }
    export interface SkyWindSource {
        kind:"gust_front"|"radial_blast"|"vortex"|"downwash"|"thermal";
        x:number;y:number;z:number;radiusM:number;speedMps:number;
        directionX?:number;directionZ?:number;
        delaySeconds?:number;durationSeconds?:number;
    }
    export interface SkyWindEvent extends SkyWindSample {
        readonly position:Readonly<Vector3>;
        readonly simulationSeconds:number;
        readonly gusting:boolean;
    }
    export interface SkySettings {
        /** Project-authored source selection, shared by Editor and Player. */
        mode?:"disabled"|"procedural"|"drawable"|"hybrid";
        drawable?:string; // VFS asset reference, e.g. worlds/sky.ydd@layer
        preset?:string;
        enabled?:boolean;paused?:boolean;
        sun?:boolean;moon?:boolean;stars?:boolean;clouds?:boolean;
        /** Local solar time, 0 <= timeOfDay < 24. */
        timeOfDay?:number;
        /** Duration of one simulated day, in real seconds. */
        dayLengthSeconds?:number;
        latitudeDegrees?:number;
        dayOfYear?:number;
        moonPhase?:number;
        cloudCoverage?:number;cloudSpeed?:number;
        /** Prevailing direction in degrees, 0 = +Z and 90 = +X. */
        windHeadingDegrees?:number;
        /** Strength of spatial and temporal gusts, in [0, 1]. */
        windGustiness?:number;
        haze?:number; fogDensity?:number;
        sunIntensity?:number;moonIntensity?:number;starDensity?:number;
    }
    /** A complete, validated atmosphere sample; all six fields are required. */
    export interface SkyTimeCycleValues {
        sunIntensity:number;moonIntensity:number;cloudCoverage:number;
        fogDensity:number;haze:number;starDensity:number;
    }
    /** Cyclic local-solar-time key; 0 <= hour < 24. */
    export interface SkyTimeCycleKey extends SkyTimeCycleValues {
        hour:number;
    }
    export interface SkyState extends Required<SkySettings> {
        readonly sunDirection:Readonly<Vector3>;
        readonly moonDirection:Readonly<Vector3>;
        readonly sunElevationDegrees:number;
        readonly moonElevationDegrees:number;
        readonly moonIllumination:number;
        readonly worldSeconds:number;
        readonly lightningFlash:number;
        readonly airTemperatureCelsius:number;
        readonly relativeHumidity:number;
        readonly pressureHpa:number;
        readonly dewPointCelsius:number;
        readonly atmosphereInfluence:number;
        readonly atmosphereFeatureId:number;
        readonly lightningStrike:Readonly<{id:number;stormCellId:number;position:Readonly<Vector3>;timeSeconds:number;origin:Readonly<Vector3>;resolved:boolean}>;
        readonly lightningStrikes:readonly SkyState["lightningStrike"][];
        readonly listenerPosition:Readonly<Vector3>;
        readonly daylight:number;
        readonly cloudOffset:number;
        readonly cloudProfileActive:boolean;
        readonly timeCycleKeys:number;
        readonly timeCycleModifierActive:boolean;
        readonly environmentVolumeCount:number;
        readonly activeEnvironmentVolumes:number;
        readonly environmentTopPriority:number;
        readonly environmentTopWeight:number;
        readonly weatherInfluence:number;
        readonly interiorInfluence:number;
        readonly underwaterInfluence:number;
        readonly isUnderwater:boolean;
        readonly revision:number;
    }
    /** Asynchronous native sky/ambient sample, not a GI light-probe solution. */
    export interface SkyAmbientSample {
        readonly ticket:number;
        readonly sourceRevision:number;
        readonly position:Readonly<Vector3>;
        readonly daylight:number;
        readonly sunIntensity:number;
        readonly moonIntensity:number;
        readonly cloudCoverage:number;
        readonly fogDensity:number;
        readonly haze:number;
        readonly activeVolumes:number;
        readonly topPriority:number;
    }
    /** Built-in atmosphere provider, works with Vulkan/D3D12 sky meshes. */
    export interface SkyAtmosphereFeature {
        kind:"storm_cell"|"weather_front";
        id:number; x:number; z:number; radiusM:number;
        radiusZM?:number; velocityX?:number; velocityZ?:number;
        normalX?:number; normalZ?:number; strength?:number;
        durationSeconds?:number; cloudBaseM?:number;
        temperatureOffsetC?:number; pressureOffsetHpa?:number;
        humidity?:number; windMps?:number; updraftMps?:number; downdraftMps?:number;
        preset?:"clear"|"scattered"|"overcast"|"rain"|"storm"|"hurricane"|"snow"|"fog";
    }
    export interface SkyAtmosphereSample {
        readonly airTemperatureCelsius:number; readonly relativeHumidity:number;
        readonly pressureHpa:number; readonly dewPointCelsius:number;
        readonly influence:number; readonly featureId:number;
        readonly rainIntensity:number; readonly snowIntensity:number;
        readonly cloudCoverage:number; readonly wind:SkyWindSample;
    }
    /** Recorded world-weather audio driven by the native sky state. */
    export interface SkyWeatherAudioStatus {
        readonly installed:boolean;
        readonly enabled:boolean;
        readonly available:boolean;
        readonly asset:string;
        readonly wind:number;
        readonly rain:number;
        readonly pendingThunder:number;
        readonly lastStrikeId:number;
        readonly lastPropagation:{
            strikeId:number;distanceMeters:number;
            soundSpeedMps:number;delaySeconds:number;
        } | null;
        readonly windPlaying:boolean;
        readonly rainPlaying:boolean;
        readonly activeAmbientVoices:number;
        readonly recordedOnly:true;
        readonly proceduralNoise:false;
    }
    export class SkyWeatherAudio {
        private constructor();
        static install():boolean;
        static uninstall():void;
        static enable(value?:boolean):boolean;
        static status():Readonly<SkyWeatherAudioStatus>;
    }

    export class Sky {
        static configureAtmosphere(features:readonly SkyAtmosphereFeature[]):Readonly<SkyState>;
        static clearAtmosphere():Readonly<SkyState>;
        static atmosphereAt(position:Readonly<Vector3>):Readonly<SkyAtmosphereSample>;
        static configure(settings?:SkySettings):Readonly<SkyState>;
        /** Sample horizontal wind in metres per second at a world position. */
        static configureWindSources(sources:readonly SkyWindSource[]):Readonly<SkyState>;
        static clearWindSources():Readonly<SkyState>;
        static windAt(position:Readonly<Vector3>):SkyWindSample;
        /** World-space listener (metres); scene camera/Player.eye is authoritative. */
        static setObserver(position:Readonly<Vector3>):boolean;
        /** Register an actual impact coordinate; returns the unique strike event. */
        static registerLightningStrike(position:Readonly<Vector3>):Readonly<{id:number;position:Readonly<Vector3>;timeSeconds:number}>;
        static state():Readonly<SkyState>;
        static enable(value?:boolean):Readonly<SkyState>;
        /** Queue non-blocking spatial sampling on the native worker thread. */
        static requestAmbient(position:Readonly<Vector3>):number;
        /** Null means pending/unknown/stale. Completed results are consumed. */
        static pollAmbient(ticket:number):Readonly<SkyAmbientSample>|null;
        static setTimeOfDay(hours:number,minutes?:number):Readonly<SkyState>;
        static pause(paused?:boolean):Readonly<SkyState>;
        /** Configure an immutable 24-hour curve (1..64 distinct keys). */
        static configureTimeCycle(keys:readonly SkyTimeCycleKey[]):Readonly<SkyState>;
        static clearTimeCycle():Readonly<SkyState>;
        static setTimeCycleModifier(values:SkyTimeCycleValues,fadeSeconds?:number):Readonly<SkyState>;
        static clearTimeCycleModifier(fadeSeconds?:number):Readonly<SkyState>;
        static configureCloudProfile(xml:string):Readonly<SkyState>;
        static exportCloudProfile():string|null;
        static clearCloudProfile():Readonly<SkyState>;
        static setCloudCoverage(coverage:number):Readonly<SkyState>;
        /** Set cloud coverage 0..1 or change enabled, coverage and UV speed. */
        static setClouds(settings?:number|{enabled?:boolean;coverage?:number;speed?:number}):Readonly<SkyState>;
        static setSun(settings?:boolean|{enabled?:boolean;intensity?:number}):Readonly<SkyState>;
        static setMoon(settings?:boolean|{enabled?:boolean;intensity?:number;phase?:number}):Readonly<SkyState>;
        static setStars(settings?:boolean|{enabled?:boolean;density?:number}):Readonly<SkyState>;
        static setDayLength(seconds:number):Readonly<SkyState>;
        /** Imports an external local authored weather catalog from project VFS. */
        static importWeatherProfiles(vfsPath:string):number;
        static setWeatherPreset(preset:string,fadeSeconds?:number):Readonly<SkyState>;
        static clearWeatherPreset(fadeSeconds?:number):Readonly<SkyState>;
        static advance(seconds:number):Readonly<SkyState>;
        static reset():Readonly<SkyState>;
        static get timeOfDay():number;
        static get sunDirection():Readonly<Vector3>;
        static get moonDirection():Readonly<Vector3>;
        static get daylight():number;
    }
    export interface ShaderCatalogEntry {
        readonly path:string;
        readonly language:"hlsl"|"glsl";
        readonly system:string;
    }
    export interface ShaderCatalog {
        readonly provider:string|null;
        readonly hotReload:boolean;
        readonly builtin:readonly ShaderCatalogEntry[];
    }
    export interface RenderShaderAsset {
        readonly path:string;
        readonly language:"hlsl"|"glsl";
        readonly source:string;
    }
    export class RenderShaders {
        static catalog():Readonly<ShaderCatalog>;
        static source(path:string):string;
        static load(path:string):Readonly<RenderShaderAsset>;
        /** Queue an already compiled project material shader (.spv or .dxil). */
        static queueCompiled(sourcePath:string,binaryPath:string):number;
        static poll():Readonly<{pending:boolean;completed:readonly string[]}>;
        static get supportsHotReload():boolean;
    }
    export interface RenderShadowsState {
        readonly provider:string|null;
        readonly requested:boolean;
        readonly filter:"pcss"|"pcf"|"off";
        readonly cascades:number;
        readonly verifiedOnGpu:boolean;
        readonly requiresProviderRestart:boolean;
    }
    export interface RenderShadowCapabilities {
        readonly csm:boolean;
        readonly pcf:boolean;
        readonly pcss:boolean;
        readonly runtimeToggle:boolean;
    }
    export class RenderShadows {
        static state():Readonly<RenderShadowsState>;
        static capabilities():Readonly<RenderShadowCapabilities>;
    }
    export class RenderProvider {
        static name():string|null;
        static providerVersion():string|null;
        static version():string;
        static setDetailLevel(level:"balanced"|"high"|"ultra"|"cinematic"):unknown;
        static detailLevel():string;
    }
    export class Render {
        static readonly provider:typeof RenderProvider;
        static readonly shaders:typeof RenderShaders;
        static readonly shadows:typeof RenderShadows;
        static readonly sky:typeof Sky;
        static version():string;
        static setDetailLevel(level:"balanced"|"high"|"ultra"|"cinematic"):unknown;
        static detailLevel():string;
    }
    export class Capabilities {
        private constructor();
        static has(name:string):boolean;
        static require(name:string):boolean;
        static list():Readonly<Record<string,boolean>>;
    }
    export class EngineCapabilityError extends Error {
        readonly code:"CAPABILITY_UNAVAILABLE";
        readonly capability:string;
    }
    export class Logger {
        static debug(message: string): void;
        static info(message: string): void;
        static warn(message: string): void;
        static error(message: string): void;
    }

    export interface ScriptOwner {
        readonly id?:string;
        readonly index?:number;
    }
    export class Time {
        private constructor();
        /** Retain the shared simulation clock; release this ownership once. */
        static attach():()=>boolean;
        /** Legacy manual release; prefer the disposer returned by attach(). */
        static release():void;
        /** Release all clock owners and detach native subscriptions. */
        static detach():void;
        static readonly delta:number;
        static readonly elapsed:number;
        static readonly frame:number;
    }
    export class ScheduledTask {
        private constructor();
        cancel():boolean;
    }
    export class Scheduler {
        constructor(onError?:(error:unknown)=>void);
        after(seconds:number,callback:()=>void):ScheduledTask;
        every(seconds:number,callback:()=>void):ScheduledTask;
        update(dt:number):void;
        readonly pending:number;
        dispose():boolean;
    }
    export class ScriptContext {
        constructor(options?:{entity?:Entity | AuthoredEntityHandle | null;
            owner?:ScriptOwner | null});
        readonly entity:Entity | AuthoredEntityHandle | null;
        readonly owner:ScriptOwner | null;
        readonly active:boolean;
        readonly scheduler:Scheduler;
        own<T extends {dispose?():unknown;cancel?():unknown;
            uninstall?():unknown;destroy?():unknown} | (()=>unknown)>(resource:T):T;
        listen(name:string,handler:(payload:any)=>void):()=>boolean;
        after(seconds:number,callback:()=>void):ScheduledTask;
        every(seconds:number,callback:()=>void):ScheduledTask;
        tick(dt:number):void;
        dispose():boolean;
    }
    export class ECS {
        static available(operation?:string):boolean;
        static has(entity:string | Entity | AuthoredEntityHandle,name:string):boolean;
        static get<T=unknown>(entity:string | Entity | AuthoredEntityHandle,name:string):T;
        static set(entity:string | Entity | AuthoredEntityHandle,
            name:string,value:Record<string,unknown>):unknown;
        static remove(entity:string | Entity | AuthoredEntityHandle,name:string):unknown;
        static query(required:string[]):unknown;
    }
    export interface AnimationCatalogEntry {
        readonly name:string;
        readonly source:string;
        readonly clip:string;
    }
    export class Assets {
        /** Authored XML animation roles for a weapon model (single YCD source). */
        static weaponAnimations(kind:string):Readonly<{
            dictionary:string;idle:string;fire:string;reload:string;empty:string;
        }>;
        static readAnimationManifest(path: string): string;
        static animationLibrary(path:string):readonly AnimationCatalogEntry[];
        static characterPrefab(path:string):Readonly<{
            resources:CharacterResources;
            states:CharacterStates;
            locomotion:NonNullable<CharacterOptions["locomotion"]>;
        }>;
        static available(kind:string):boolean;
        static prefab(path:string,options?:{position?:Vector3;collision?:boolean;mass?:number;physics?:"authored"|"visual"}):PrefabInstance;
        static ui(path:string,options?:WorldUiOptions):UIRoot;
        static open(path:string,kind:string,options?:Record<string,unknown>):unknown;
    }

    export abstract class PlayerScript extends Script {
        readonly enabled: boolean;
        readonly active: boolean;
        readonly playing: boolean;
        readonly options: Readonly<PlayerConfiguration> | null;
    }

    export abstract class Script {
        constructor(options?:{entity?:Entity | AuthoredEntityHandle | null;
            owner?:ScriptOwner | null});
        readonly installed:boolean;
        readonly context:ScriptContext | null;
        readonly entity:Entity | AuthoredEntityHandle | null;
        listen(name:string,handler:(payload:any)=>void):()=>boolean;
        own<T extends {dispose?():unknown;cancel?():unknown;
            uninstall?():unknown;destroy?():unknown} | (()=>unknown)>(resource:T):T;
        after(seconds:number,callback:()=>void):ScheduledTask;
        every(seconds:number,callback:()=>void):ScheduledTask;
        uninstall():boolean;
        install():this;
        start():void;
        update(deltaTime:number):void;
        stop():void;
        onDestroy():void;
    }

    export abstract class EntityScript extends Script {
        constructor(options:{entity:Entity | AuthoredEntityHandle;owner?:ScriptOwner});
        readonly entity:Entity | AuthoredEntityHandle;
        onStart():void;
        onUpdate(dt:number):void;
        onStop():void;
    }
    export abstract class ComponentScript extends EntityScript {
        constructor(options:{entity:Entity | AuthoredEntityHandle;
            component:string;owner?:ScriptOwner});
        readonly componentName:string;
        readonly component:unknown;
    }
}
