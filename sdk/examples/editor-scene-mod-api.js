// Paste this expression into the NorthStar Qt Editor Script Console.
// Requires "Allow editor metadata reads". It does not write any scene data.
// A real mod host will execute scripts from assets; that lifecycle is separate.
(() => {
  const revision = engine.editor.commands.getRevision();
  const first = engine.editor.scene.listObjectsPage(0, revision);
  const maxPages = 4; // bounded console sample: 512 actors maximum
  const pages = Math.min(Math.ceil(first.total / 128), maxPages);
  const objects = [...first.objects];
  for (let page = 1; page < pages; page++) {
    const next = engine.editor.scene.listObjectsPage(page, revision);
    if (next.revision !== revision) throw new Error("Scene revision drift");
    objects.push(...next.objects);
  }
  const actor = objects[0] || null;
  const components = actor
    ? engine.editor.scene.listComponents(actor.id)
    : [];
  const fields = actor
    ? components.map(component => ({
        type: component.type,
        // null means missing, opaque or unregistered; no binary payload.
        reflected: engine.editor.scene.getComponentFields(
          actor.id, component.type, revision
        )
      }))
    : [];
  return {
    sceneRevision: revision,
    totalActors: first.total,
    inspectedActors: objects.length,
    truncated: objects.length < first.total,
    firstActor: actor,
    components: fields
  };
})()
