// Typed, revisioned document Commands API for project Startup Timelines.
// Undo/Redo is in-memory until an explicit QSaveFile commit; no frame-time I/O.
// NorthStar Editor registry: engine.editor.startup-timeline v1.
#pragma once
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace northstarcpp::editor {
struct StartupTimelineCommandBatch {
    std::string json;
    std::string description;
    std::uint64_t expected_revision=0;
};
struct StartupTimelineCommandReceipt {
    bool changed=false;
    std::uint64_t revision=0;
    std::string json;
    std::string description;
};
class IEditorStartupTimelineCommandsApi {
public:
    virtual ~IEditorStartupTimelineCommandsApi()=default;
    virtual std::uint64_t revision() const noexcept=0;
    virtual std::string document() const=0;
    virtual StartupTimelineCommandReceipt execute(
        StartupTimelineCommandBatch const& batch) const=0;
    virtual StartupTimelineCommandReceipt undo(std::uint64_t revision) const=0;
    virtual StartupTimelineCommandReceipt redo(std::uint64_t revision) const=0;
    virtual bool canUndo() const noexcept=0;
    virtual bool canRedo() const noexcept=0;
};
class StartupTimelineCommandHistory final:public IEditorStartupTimelineCommandsApi {
public:
    struct Step {std::string before,after,description;};
    struct Journal {std::vector<Step> steps;std::size_t cursor=0;};
    Journal journal() const {return {steps_,cursor_};}
    // Only restore history that exactly matches the loaded saved document.
    void restore(Journal journal,std::string const& saved) {
        if(saved!=current_ || journal.steps.size()>128 ||
           journal.cursor>journal.steps.size())
            throw std::invalid_argument("Startup history does not match saved document");
        for(std::size_t i=0;i<journal.steps.size();++i) {
            auto const& step=journal.steps[i];
            if(step.before.size()>262144u||step.after.size()>262144u||
               step.before==step.after||step.description.size()>4096u||
               (i && journal.steps[i-1].after!=step.before))
                throw std::invalid_argument("Invalid Startup history chain");
        }
        if(!journal.steps.empty()) {
            auto const& at=journal.cursor?journal.steps[journal.cursor-1].after:
                journal.steps.front().before;
            if(at!=saved)throw std::invalid_argument("Startup history cursor mismatch");
        }
        steps_=std::move(journal.steps);cursor_=journal.cursor;++revision_;
    }
    void reset(std::string document) {
        if(document.size()>262144u)throw std::invalid_argument("Oversized Startup Timeline");
        current_=std::move(document);
        steps_.clear();cursor_=0;++revision_;
    }
    std::uint64_t revision() const noexcept override {return revision_;}
    std::string document() const override {return current_;}
    bool canUndo() const noexcept override {return cursor_!=0;}
    bool canRedo() const noexcept override {return cursor_<steps_.size();}
    StartupTimelineCommandReceipt execute(
        StartupTimelineCommandBatch const& batch) const override {
        require_revision(batch.expected_revision);
        if(batch.json.size()>262144u)
            throw std::invalid_argument("Startup Timeline command exceeds 256KiB");
        if(batch.json==current_)return {false,revision_,current_,batch.description};
        steps_.resize(cursor_);
        steps_.push_back({current_,batch.json,batch.description});
        if(steps_.size()>128u)steps_.erase(steps_.begin());
        cursor_=steps_.size();current_=batch.json;++revision_;
        return {true,revision_,current_,batch.description};
    }
    StartupTimelineCommandReceipt undo(std::uint64_t revision) const override {
        require_revision(revision);
        if(!canUndo())throw std::out_of_range("No Startup Timeline undo checkpoint");
        auto const& entry=steps_.at(cursor_-1);
        current_=entry.before;--cursor_;++revision_;
        return {true,revision_,current_,entry.description};
    }
    StartupTimelineCommandReceipt redo(std::uint64_t revision) const override {
        require_revision(revision);
        if(!canRedo())throw std::out_of_range("No Startup Timeline redo checkpoint");
        auto const& entry=steps_.at(cursor_);
        current_=entry.after;++cursor_;++revision_;
        return {true,revision_,current_,entry.description};
    }
private:
    void require_revision(std::uint64_t expected) const {
        if(expected==0 || expected!=revision_)
            throw std::runtime_error("Startup Timeline revision conflict");
    }
    mutable std::uint64_t revision_=1;
    mutable std::string current_;
    mutable std::vector<Step> steps_;
    mutable std::size_t cursor_=0;
};
} // namespace northstarcpp::editor
