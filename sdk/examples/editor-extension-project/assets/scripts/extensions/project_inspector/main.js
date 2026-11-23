// Project Inspector: example of an independent, persistent Editor V8 extension.
// Install the sample 'assets/scripts/extensions' folder in a NorthStar project.
// In View > Editor Script Console, enable editor metadata reads and click
// 'Load / Reload Project Extensions'. No scene-write permission is requested.
"use strict";
(() => {
  const state = {
    id: "project_inspector",
    loads: 0,
    sceneChanges: 0,
    sceneSaves: 0,
    lastSceneRevision: null,
    visibleActors: 0,
    error: null
  };

  // The engine owns the authoring scene. The extension only reads detached
  // snapshots through versioned services; it never keeps a native Scene*.
  const refresh = () => {
    const revision = engine.editor.commands.getRevision();
    const page = engine.editor.scene.listObjectsPage(0, revision);
    state.lastSceneRevision = revision;
    state.visibleActors = page.objects.filter(actor => actor.visible).length;
    return page.total;
  };

  engine.on("northstar.extension.loaded", (event) => {
    if (event.id !== state.id) return;
    state.loads++;
    try { refresh(); } catch (error) { state.error = String(error); }
  });

  engine.on("northstar.editor.scene.changed", (event) => {
    state.sceneChanges++;
    try { refresh(); } catch (error) { state.error = String(error); }
  });

  engine.on("northstar.editor.scene.opened", () => {
    try { refresh(); } catch (error) { state.error = String(error); }
  });

  engine.on("northstar.editor.scene.saved", () => {
    state.sceneSaves++;
  });

  // Future engine.editor.extensions diagnostics API can expose a sanitized
  // status snapshot. The state remains inside this extension's private realm.
  globalThis.northstarProjectInspector = state;
})();
