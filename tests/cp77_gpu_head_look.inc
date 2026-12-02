// Renderer-owned capture for a source-backed skinned head in six directions.
// This is near/far viewport QA, NOT a Player FPS/TPP acceptance substitute.
void run_cp77_head_gpu_qa(
    northstarcpp::Viewport& viewport,northstarcpp::Scene& scene,
    northstarcpp::CameraPose& eye,std::uint64_t entity,
    std::filesystem::path out,
    std::function<void()> draw) {
    std::filesystem::create_directories(out);
    for(auto const& camera:std::vector<std::pair<std::string,float>>{
            {"body",2.65f},{"face",.90f}}) {
        eye.position={0.f,1.64f,-camera.second};
        eye.fov_y_degrees=44.f;
        std::optional<northstarcpp::Viewport::CapturedFrame> forward;
        for(auto const& step:std::vector<std::pair<std::string,std::string>>{
               {"front","0 0 1 1"},{"right",".65 0 1 1"},
               {"left","-.65 0 1 1"},{"up","0 .5 1 1"},
               {"down","0 -.5 1 1"}}) {
            scene.components.push_back({entity,"engine.model.look_direction",1,step.second});
            for(int i=0;i<65;++i)draw();
            require(viewport.request_scene_frame_capture(),"GPU head capture request");
            draw();
            std::this_thread::sleep_for(std::chrono::milliseconds(35));
            auto frame=viewport.read_scene_frame_capture();
            for(int wait=0;!frame&&wait<75;++wait){
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
                frame=viewport.read_scene_frame_capture();
            }
            require(frame.has_value(),"GPU head capture completion");
            save_ppm(out/(camera.first+"_"+step.first+".ppm"),*frame);
            if(step.first=="front")forward=*frame;
            else {
                const auto moved=changed(*forward,*frame);
                std::cout<<"CP77_GPU_HEAD camera="<<camera.first
                    <<" look="<<step.first<<" changed_pixels="<<moved<<"\n";
                require(moved>100,"Head gaze not visible in GPU frame");
            }
            scene.components.pop_back();
        }
    }
    std::cout<<"CP77_GPU_HEAD_CAPTURE_PASS near_far=2 directions=5\n";
}
