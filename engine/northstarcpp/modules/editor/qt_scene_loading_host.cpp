// Dedicated OS process for a permanently responsive NorthStar loading UI.
// Qt Widgets live exclusively on this process's main GUI thread; expensive
// editor scene updates run in the editor process, not here.
#include "qt_scene_loading_dialog.hpp"
#include "qt_scene_loading_ipc.hpp"
#include <QApplication>
#include <QCoreApplication>
#include <QSharedMemory>
#include <QTimer>
#include <QDebug>
#include <QStringList>
#include <cstdint>
#ifdef Q_OS_WIN
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

int main(int argc,char** argv) {
    QApplication application(argc,argv);
    application.setApplicationName(QStringLiteral("NorthStar Loading Host"));
    application.setQuitOnLastWindowClosed(false);
    auto const arguments=application.arguments();
    if(arguments.size()!=2 || arguments.at(1).isEmpty())return 2;

    QSharedMemory ipc(arguments.at(1));
    if(!ipc.attach(QSharedMemory::ReadWrite)) {
        qWarning("NorthStar loading host: cannot attach to editor IPC");
        return 3;
    }
    auto snapshot=[&]() {
        northstarcpp::editor::loadingipc::State state{};
        if(!ipc.lock()) {
            state.signature=0;
            return state;
        }
        if(auto const* ptr=reinterpret_cast<
            northstarcpp::editor::loadingipc::State const*>(ipc.constData()))
            state=*ptr;
        ipc.unlock();
        return state;
    };
    auto initial=snapshot();
    if(initial.signature!=northstarcpp::editor::loadingipc::magic ||
       initial.protocol!=northstarcpp::editor::loadingipc::version)
        return 4;

#ifdef Q_OS_WIN
    // Prefer responsive UI scheduling over CPU-intensive engine work without
    // assigning real-time priority (which could starve audio/input/system).
    SetPriorityClass(GetCurrentProcess(),ABOVE_NORMAL_PRIORITY_CLASS);
    HANDLE const parent=OpenProcess(SYNCHRONIZE,FALSE,initial.producer_pid);
    if(!parent)return 5;
#endif
    northstarcpp::editor::QtSceneLoadingDialog dialog(
        QString::fromUtf8(initial.project));
    dialog.setSynchronousPaintEnabled(false);
    dialog.configureStages(int(initial.total),int(initial.scene_offset));
    dialog.advance(int(initial.completed),QString::fromUtf8(initial.phase),
                   QString::fromUtf8(initial.detail));
    dialog.show();
    dialog.raise();
    std::uint32_t revision=initial.revision;
    std::uint32_t stage_total=initial.total;
    std::uint32_t stage_offset=initial.scene_offset;
    QTimer poll;
    poll.setTimerType(Qt::PreciseTimer);
    poll.setInterval(32); // IPC and watchdog; spinner has its own 16 ms timer.
    QObject::connect(&poll,&QTimer::timeout,&application,[&] {
#ifdef Q_OS_WIN
        if(WaitForSingleObject(parent,0)==WAIT_OBJECT_0) {
            application.quit();
            return;
        }
#endif
        auto state=snapshot();
        if(state.signature!=northstarcpp::editor::loadingipc::magic ||
           state.protocol!=northstarcpp::editor::loadingipc::version ||
           state.stop!=0) {
            application.quit();
            return;
        }
        if(state.revision!=revision) {
            revision=state.revision;
            // Resetting QProgressBar on every IPC tick caused visible 0->N
            // flashes. Only change the range when the stage schema changes.
            if(state.total!=stage_total || state.scene_offset!=stage_offset) {
                stage_total=state.total;
                stage_offset=state.scene_offset;
                dialog.configureStages(int(stage_total),int(stage_offset));
            }
            dialog.advance(int(state.completed),
                           QString::fromUtf8(state.phase),
                           QString::fromUtf8(state.detail));
        }
        // Heartbeat is written *by the independent helper's GUI event loop*.
        // The editor can verify this keeps moving while its own thread sleeps.
        if(ipc.lock()) {
            auto* ptr=reinterpret_cast<
                northstarcpp::editor::loadingipc::State*>(ipc.data());
            if(ptr && ptr->signature==northstarcpp::editor::loadingipc::magic) {
                ++ptr->animation_ticks;
                ptr->acknowledged_revision=revision;
            }
            ipc.unlock();
        }
    });
    poll.start();
    auto const result=application.exec();
#ifdef Q_OS_WIN
    CloseHandle(parent);
#endif
    return result;
}
