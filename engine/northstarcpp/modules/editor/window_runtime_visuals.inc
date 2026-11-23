    // Per-frame visuals are separate from the PhysicsScene used by Jolt and scripts.
    Scene const& prepare_runtime_visual_scene(
        diagnostics::FrameProfileScope& profile, bool first_person_script)
    {
        auto const& source = preview->scene();
        if (!first_person_script && script_object_colors.empty() &&
            script_ai_controllers.empty() && script_animation_visuals.empty() &&
            script_model_look_directions.empty() &&
            (!script_vehicle || (script_vehicle->count() == 0 &&
                script_vehicle_occupant_seats.empty() &&
                std::none_of(source.components.begin(), source.components.end(),
                    [](SceneComponentBlob const& record) {
                        return record.type == runtime_frame::vehicle_seat_binding_type;
                    })))) {
            return source;
        }

        auto& visual = vehicle_visual_scene_scratch;
        visual = source;
        profile.measure(diagnostics::FrameStage::animation, [&] {
            apply_vehicle_visuals(visual);
            if (first_person_script)
                vehicle_traffic::visual::apply(visual, script_vehicle_junctions);
            sync_vehicle_seat_ik(visual);
        });

        for (auto const& [index, color] : script_object_colors)
            if (index < visual.objects.size())
                visual.objects[index].color = color;
        apply_ai_visual_facing(visual);
        apply_scene_animation_visuals(visual);
        append_visual_components(visual, "engine.model.look_direction",
                                 script_model_look_directions);

        if (first_person_script) {
            append_visual_components(visual, "engine.model.visual_mode",
                                     script_model_visual_modes);
            runtime_animation_overrides.apply(visual.components, script_model_animations);
            append_visual_components(visual, "engine.model.bone_attachment",
                                     script_model_bone_attachments);
        }
        return visual;
    }

    static void append_visual_components(Scene& visual, std::string_view type,
        std::unordered_map<std::uint64_t, std::string> const& values)
    {
        for (auto const& [id, payload] : values)
            visual.components.push_back({id, std::string(type), 1, payload});
    }
