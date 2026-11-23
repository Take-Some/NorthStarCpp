// NorthStarCpp — bounded, project-owned Qt TimeCycle timeline debugger.
// This authoring window uses the same native profile parser/sampler as Player.
#pragma once
#include <northstarcpp/sky_environment.hpp>
#include <northstarcpp/sky_timecycle_profile.hpp>
#include <QBuffer>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QSlider>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QXmlStreamWriter>
#include <array>
#include <functional>
#include <stdexcept>

namespace northstarcpp::editor::sky_timeline {
inline QString cell(QTableWidget const& table,int row,int column) {
    auto const* item=table.item(row,column);
    return item?item->text().trimmed():QString{};
}
inline double number(QTableWidget const& table,int row,int column) {
    bool valid=false;
    auto const value=cell(table,row,column).toDouble(&valid);
    if(!valid || !std::isfinite(value))
        throw std::invalid_argument("Timeline cell must be a finite number");
    return value;
}
inline QString fmt(double v) {return QString::number(v,'g',12);}
inline void row(QTableWidget& table,QStringList values) {
    const int index=table.rowCount();
    table.insertRow(index);
    for(int column=0;column<values.size();++column)
        table.setItem(index,column,new QTableWidgetItem(values[column]));
}
inline std::array<QString,6> fields(SkyTimeCycleValues const& v) {
    return {fmt(v.sun_intensity),fmt(v.moon_intensity),fmt(v.cloud_coverage),
            fmt(v.fog_density),fmt(v.haze),fmt(v.star_density)};
}
inline void add_key(QTableWidget& table,SkyTimeCycleKey const& key) {
    auto const v=fields(key.values);
    QStringList values{fmt(key.hour)};
    for(auto const& entry:v)values.push_back(entry);
    row(table,values);
}
inline void add_volume(QTableWidget& table,SkyEnvironmentVolume const& v) {
    QStringList values{QString::fromStdString(v.id),
        v.kind==SkyVolumeKind::Interior?"interior":
            v.kind==SkyVolumeKind::Underwater?"underwater":"weather",
        v.shape==SkyVolumeShape::Sphere?"sphere":"box",
        fmt(v.center.x),fmt(v.center.y),fmt(v.center.z),
        fmt(v.half_extents.x),fmt(v.half_extents.y),fmt(v.half_extents.z),
        fmt(v.radius),fmt(v.fade_distance),fmt(v.strength),
        QString::number(v.priority),v.enabled?"true":"false",
        v.precipitation==SkyPrecipitation::Rain?"rain":
        v.precipitation==SkyPrecipitation::Snow?"snow":"none",
        fmt(v.precipitation_intensity)};
    for(auto const& entry:fields(v.values))values.push_back(entry);
    row(table,values);
}
inline void emit_values(QXmlStreamWriter& writer,
                         QTableWidget const& table,int row,int first) {
    static constexpr std::array<char const*,6> names{
        "sunIntensity","moonIntensity","cloudCoverage","fogDensity","haze","starDensity"};
    for(int i=0;i<6;++i)
        writer.writeAttribute(names[i],fmt(number(table,row,first+i)));
}
inline QByteArray serialize(QTableWidget const& keys,QTableWidget const& volumes) {
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if(!buffer.open(QIODevice::WriteOnly))
        throw std::runtime_error("Cannot create TimeCycle XML buffer");
    QXmlStreamWriter writer(&buffer);
    writer.setAutoFormatting(true);
    writer.writeStartDocument();
    writer.writeStartElement("timecycle");
    writer.writeAttribute("version","1");
    for(int index=0;index<keys.rowCount();++index) {
        writer.writeEmptyElement("key");
        writer.writeAttribute("hour",fmt(number(keys,index,0)));
        emit_values(writer,keys,index,1);
    }
    for(int index=0;index<volumes.rowCount();++index) {
        writer.writeEmptyElement("volume");
        const auto id=cell(volumes,index,0);
        const auto kind=cell(volumes,index,1);
        const auto shape=cell(volumes,index,2);
        writer.writeAttribute("id",id);
        writer.writeAttribute("kind",kind);
        writer.writeAttribute("shape",shape);
        static constexpr std::array<char const*,7> coord{
            "x","y","z","hx","hy","hz","radius"};
        for(int i=0;i<7;++i)
            writer.writeAttribute(coord[i],fmt(number(volumes,index,3+i)));
        writer.writeAttribute("fade",fmt(number(volumes,index,10)));
        writer.writeAttribute("strength",fmt(number(volumes,index,11)));
        writer.writeAttribute("priority",fmt(number(volumes,index,12)));
        const auto enabled=cell(volumes,index,13);
        if(enabled!="true" && enabled!="false")
            throw std::invalid_argument("Volume enabled field must be true or false");
        writer.writeAttribute("enabled",enabled);
        const auto precipitation=cell(volumes,index,14);
        if(precipitation!="none" && precipitation!="rain" &&
           precipitation!="snow")throw std::invalid_argument(
               "Precipitation type must be none/rain/snow");
        writer.writeAttribute("precipitation",precipitation);
        writer.writeAttribute("precipitationIntensity",
                              fmt(number(volumes,index,15)));
        emit_values(writer,volumes,index,16);
    }
    writer.writeEndElement();
    writer.writeEndDocument();
    buffer.close();
    // The native Player parser is the single profile validation contract.
    (void)timecycle_profile::parse(bytes.toStdString());
    return bytes;
}

inline bool edit(QWidget* parent,QString const& filename,
                 double initial_hour=12.0,
                 std::function<void(double)> gpuPreview={}) {
    timecycle_profile::Profile profile;
    QFile original(filename);
    if(original.exists()) {
        if(!original.open(QIODevice::ReadOnly) ||
           original.size()>128*1024)
            throw std::runtime_error("TimeCycle profile cannot be read");
        profile=timecycle_profile::parse(original.readAll().toStdString());
        // Windows blocks atomic QSaveFile replacement if QFile holds the source.
        original.close();
    } else {
        SkyTimeCycleKey morning;
        morning.hour=6.0;
        SkyTimeCycleKey noon;noon.hour=12.;
        SkyTimeCycleKey evening;evening.hour=18.;
        SkyTimeCycleKey midnight;midnight.hour=0.;
        profile.keys={midnight,morning,noon,evening};
    }

    QDialog dialog(parent);
    dialog.setWindowTitle("NorthStar | TimeCycle Timeline & Volumes");
    dialog.setObjectName("skyTimeCycleTimeline");
    dialog.resize(1100,700);
    QVBoxLayout outer(&dialog);
    auto* tabs=new QTabWidget(&dialog);
    // Tab lifetime must exceed stack child widgets (avoid Qt double-delete).
    QWidget keyTab(&dialog);
    QTableWidget keys(0,7,&keyTab);
    keys.setObjectName("skyTimeCycleKeys");
    keys.setHorizontalHeaderLabels({"Hour","Sun","Moon","Clouds","Fog","Haze","Stars"});
    keys.setSelectionBehavior(QAbstractItemView::SelectRows);
    for(auto const& key:profile.keys)add_key(keys,key);
    QVBoxLayout keyLayout(&keyTab);
    keyLayout.addWidget(&keys);
    QHBoxLayout keyActions;
    QPushButton addKey("Add time key"),removeKey("Remove selected");
    keyActions.addWidget(&addKey);
    keyActions.addWidget(&removeKey);
    keyActions.addStretch();
    keyLayout.addLayout(&keyActions);
    tabs->addTab(&keyTab,"24-hour timeline");

    QWidget volumeTab(&dialog);
    QTableWidget volumes(0,22,&volumeTab);
    volumes.setObjectName("skyTimeCycleVolumes");
    volumes.setHorizontalHeaderLabels({"ID","Kind","Shape","X","Y","Z",
        "Half X","Half Y","Half Z","Radius","Fade","Strength","Priority",
        "Enabled","Precipitation","Precip intensity",
        "Sun","Moon","Clouds","Fog","Haze","Stars"});
    volumes.setSelectionBehavior(QAbstractItemView::SelectRows);
    for(auto const& volume:profile.volumes)add_volume(volumes,volume);
    QVBoxLayout volumeLayout(&volumeTab);
    volumeLayout.addWidget(&volumes);
    QHBoxLayout volumeActions;
    QPushButton addVolume("Add volume"),removeVolume("Remove selected");
    volumeActions.addWidget(&addVolume);
    volumeActions.addWidget(&removeVolume);
    volumeActions.addStretch();
    volumeLayout.addLayout(&volumeActions);
    tabs->addTab(&volumeTab,"Environment volumes");
    outer.addWidget(tabs,1);

    QLabel legend("Priority: higher values apply last; equal priorities are weight-averaged. "
                  "Fade controls distance around the volume boundary.",&dialog);
    legend.setWordWrap(true);
    outer.addWidget(&legend);
    auto* preview=new QWidget(&dialog);
    QFormLayout previewForm(preview);
    QSlider clock(Qt::Horizontal,preview);
    clock.setObjectName("skyTimeCycleClock");
    clock.setRange(0,1439);
    clock.setValue(std::clamp(int(initial_hour*60.),0,1439));
    QLabel clockText(preview);
    auto* clockRow=new QWidget(preview);
    QHBoxLayout clockLayout(clockRow);
    clockLayout.setContentsMargins(0,0,0,0);
    clockLayout.addWidget(&clock,1);
    clockLayout.addWidget(&clockText);
    previewForm.addRow("Scrub time:",clockRow);
    QDoubleSpinBox x(preview),y(preview),z(preview);
    for(auto* spin:std::array<QDoubleSpinBox*,3>{&x,&y,&z}) {
        spin->setRange(-1000000.,1000000.);
        spin->setDecimals(2);spin->setSingleStep(1.);
    }
    QWidget* positionRow=new QWidget(preview);
    QHBoxLayout positionLayout(positionRow);
    positionLayout.setContentsMargins(0,0,0,0);
    positionLayout.addWidget(&x);
    positionLayout.addWidget(&y);
    positionLayout.addWidget(&z);
    previewForm.addRow("Observer (X/Y/Z):",positionRow);
    QLabel result(preview);
    result.setObjectName("skyTimeCycleDebugger");
    result.setWordWrap(true);
    result.setTextInteractionFlags(Qt::TextSelectableByMouse);
    previewForm.addRow("Effective values:",&result);
    outer.addWidget(preview);
    QDialogButtonBox actions(QDialogButtonBox::Save|QDialogButtonBox::Cancel,&dialog);
    outer.addWidget(&actions);

    auto update=[&] {
        const int minutes=clock.value();
        clockText.setText(QString("%1:%2")
            .arg(minutes/60,2,10,QChar('0'))
            .arg(minutes%60,2,10,QChar('0')));
        try {
            auto const parsed=timecycle_profile::parse(serialize(keys,volumes).toStdString());
            SkySettings settings;
            settings.enabled=true;
            settings.time_of_day=minutes/60.;
            SkyEnvironment environment{settings};
            if(!parsed.keys.empty())environment.configure_timecycle(parsed.keys);
            if(!parsed.volumes.empty())environment.configure_volumes(parsed.volumes);
            environment.set_observer({x.value(),y.value(),z.value()});
            auto const s=environment.snapshot();
            QString zoneDetails;
            for(auto const& zone:environment.volumes().diagnose(
                    {x.value(),y.value(),z.value()})) {
                if(!zoneDetails.isEmpty())zoneDetails+="; ";
                zoneDetails+=QString::fromStdString(zone.id)+" (p"+
                    QString::number(zone.priority)+", "+fmt(zone.weight)+")";
            }
            if(zoneDetails.isEmpty())zoneDetails="none";
            result.setText(QString("Sun %1 | Moon %2 | Clouds %3 | Fog %4 | "
                                   "Haze %5 | Stars %6 | Active volumes %7 | "
                                   "Top priority %8 | Weight %9")
                .arg(fmt(s.settings.sun_intensity)).arg(fmt(s.settings.moon_intensity))
                .arg(fmt(s.settings.cloud_coverage)).arg(fmt(s.settings.fog_density))
                .arg(fmt(s.settings.haze)).arg(fmt(s.settings.star_density))
                .arg(s.active_volume_count).arg(s.top_volume_priority)
                .arg(fmt(s.top_volume_weight))+"\nActive zones: "+zoneDetails);
        } catch(std::exception const& e) {
            result.setText("Invalid TimeCycle profile: "+QString::fromUtf8(e.what()));
        }
    };
    QObject::connect(&clock,&QSlider::valueChanged,&dialog,[&](int minutes) {
        update();
        // Native GPU compositor receives only preview time, no world step.
        if(gpuPreview)gpuPreview(minutes/60.0);
    });
    QObject::connect(&x,QDoubleSpinBox::valueChanged,&dialog,update);
    QObject::connect(&y,QDoubleSpinBox::valueChanged,&dialog,update);
    QObject::connect(&z,QDoubleSpinBox::valueChanged,&dialog,update);
    QObject::connect(&keys,&QTableWidget::cellChanged,&dialog,update);
    QObject::connect(&volumes,&QTableWidget::cellChanged,&dialog,update);
    QObject::connect(&addKey,&QPushButton::clicked,&dialog,[&] {
        if(keys.rowCount()>=64)return;
        add_key(keys,{double(clock.value())/60.,{}});
        update();
    });
    QObject::connect(&removeKey,&QPushButton::clicked,&dialog,[&] {
        if(keys.currentRow()>=0)keys.removeRow(keys.currentRow());
        update();
    });
    QObject::connect(&addVolume,&QPushButton::clicked,&dialog,[&] {
        if(volumes.rowCount()>=256)return;
        SkyEnvironmentVolume zone;
        zone.id="zone_"+std::to_string(volumes.rowCount()+1);
        zone.kind=SkyVolumeKind::Interior;
        add_volume(volumes,zone);
        update();
    });
    QObject::connect(&removeVolume,&QPushButton::clicked,&dialog,[&] {
        if(volumes.currentRow()>=0)volumes.removeRow(volumes.currentRow());
        update();
    });
    QObject::connect(&actions,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    QObject::connect(&actions,&QDialogButtonBox::accepted,&dialog,[&] {
        try {
            auto const xml=serialize(keys,volumes);
            if(!QDir().mkpath(QFileInfo(filename).absolutePath()))
                throw std::runtime_error("Cannot create project timecycles directory");
            QSaveFile output(filename);
            if(!output.open(QIODevice::WriteOnly) ||
               output.write(xml)!=xml.size() || !output.commit())
                throw std::runtime_error("Cannot atomically save TimeCycle XML");
            dialog.accept();
        } catch(std::exception const& e) {
            QMessageBox::warning(&dialog,"TimeCycle validation",
                                 QString::fromUtf8(e.what()));
        }
    });
    update();
    return dialog.exec()==QDialog::Accepted;
}
} // namespace northstarcpp::editor::sky_timeline
