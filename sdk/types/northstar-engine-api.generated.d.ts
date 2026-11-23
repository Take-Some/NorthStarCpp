// GENERATED: tools/dev/generate_engine_api_script_contracts.py
// Use only in trusted Editor typings. Runtime execution requires host grants.
// The V8 global engine object uses the native capability proxy.
declare namespace NorthStarPublicEngineApi {
  interface EngineScriptMethodDescriptor {
    capability: string; method: string;
    context: "runtime" | "editor";
    permission: "runtime" | "editor.read" | "editor.entity.write" | "editor.component.write";
    returns: string; params: {name: string; type: string}[];
    granted: boolean;
  }
  interface EngineServiceDescriptor {
    name: string; provider: string; major: number; minor: number;
    context: "runtime" | "editor";
  }
  interface SceneComponentField {
    label: string; kind: "UInt32" | "Float32"; offset: number;
  }
  interface SceneComponentSchema {
    type: string; minVersion: number; maxVersion: number;
    editorFields: SceneComponentField[];
  }
  interface EditorSceneObject {
    id: string; name: string; visible: boolean;
  }
  interface EditorAssetMetadata {
    path: string; name: string; reference: string;
    kind: string; directory: boolean;
    sizeBytes: string; modifiedEpochMs: string;
    virtualChildCount: number;
  }
  interface EditorSceneSummary {
    name: string; version: number; objectCount: number;
    componentCount: number; layerCount: number; cellCount: number;
    volumeCount: number; portalCount: number;
    selectedId: string | null; dirty: boolean;
  }
  interface EditorSceneObjectPage {
    revision: string; total: number; pageIndex: number;
    objects: EditorSceneObject[];
  }
  interface EditorReflectedScalar {
    name: string; kind: 'uint32' | 'float32'; value: number;
  }
  interface EditorComponentFields {
    entityId: string; type: string; version: number;
    fields: EditorReflectedScalar[];
  }
  interface EditorSceneObjectDetails {
    id: string; parentId: string; name: string;
    layer: string; cell: string; room: string;
    asset: string; script: string;
    position: [number, number, number];
    rotation: [number, number, number];
    scale: [number, number, number];
    size: number; mass: number; color: number;
    visible: boolean; collision: boolean;
  }
  interface EditorSceneComponentDetails {
    entityId: string; type: string; version: number;
    payloadBytes: number;
  }
  interface EditorVehicleAuthoringState {
    id: string; name: string; asset: string;
    massKg: number; collision: boolean;
    componentTypes: string[];
  }
  interface EngineRuntimeProvider {
    capability: string; requestedProvider: string;
    provider: string; version: string;
    abi: number; available: boolean; external: boolean;
  }
  interface EditorCommandOperation {
    type: "rename" | "position" | "rotation" | "scale" | "visibility" | "parent" | "layer" | "componentField";
    id: string; name?: string; visible?: boolean;
    parentId?: string; layer?: string;
    value?: [number, number, number] | number;
    componentType?: string; componentVersion?: number;
    field?: string; valueKind?: 'uint32' | 'float32';
  }
  interface EditorCommandBatchReceipt {
    changed: boolean; revision: string;
    operationsApplied: number; operation: string;
  }
  interface EditorCommandReceipt {
    changed: boolean; entityId: string; transactionId: number;
    operation: string;
  }
  interface EngineApi {
    registry: {
      listServices(): EngineServiceDescriptor[];
      listMethods(): EngineScriptMethodDescriptor[];
    };
    editor: {
      assets: {
        project: {
          listPage(pageIndex: number): EditorAssetMetadata[];
          count(): number;
        };
        shared: {
          listPage(pageIndex: number): EditorAssetMetadata[];
          count(): number;
        };
      };
      reflection: {
        components: {
          listSchemas(): SceneComponentSchema[];
        };
      };
      scene: {
        listObjects(): EditorSceneObject[];
        getSummary(): EditorSceneSummary;
        getObject(id: string): EditorSceneObjectDetails | null;
        listComponents(id: string): EditorSceneComponentDetails[];
        listObjectsPage(pageIndex: number, expectedRevision: string): EditorSceneObjectPage;
        getComponentFields(id: string, type: string, expectedRevision: string): EditorComponentFields | null;
        renameObject(id: string, name: string): EditorCommandReceipt;
      };
      vehicles: {
        describe(id: string): EditorVehicleAuthoringState;
      };
      materials: {
        getAssigned(id: string): string;
      };
      runtime: {
        listProviders(): EngineRuntimeProvider[];
      };
      commands: {
        getRevision(): string;
        execute(commands: EditorCommandOperation[], expectedRevision: string): EditorCommandBatchReceipt;
      };
    };
  }
}

declare const engine: NorthStarPublicEngineApi.EngineApi;
