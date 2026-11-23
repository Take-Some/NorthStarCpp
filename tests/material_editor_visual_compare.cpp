// Pixel-grounded UE 5.3.2 / NorthStar Material Editor comparison utility.
// This does not invent Unreal screenshots or silently rescale mismatched DPI.
#include <QCoreApplication>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QStringList>
#include <QFileInfo>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <stdexcept>

namespace {
QJsonObject compare(QImage reference,QImage candidate,QImage* difference) {
    if(reference.isNull()||candidate.isNull())
        throw std::runtime_error("Both original PNG files are required");
    if(reference.size()!=candidate.size())
        throw std::runtime_error("Pixel dimensions differ; no implicit resize");
    auto const refX=reference.dotsPerMeterX();
    auto const refY=reference.dotsPerMeterY();
    auto const gotX=candidate.dotsPerMeterX();
    auto const gotY=candidate.dotsPerMeterY();
    bool const dpiKnown=refX>0&&refY>0&&gotX>0&&gotY>0;
    bool const dpiMatch=dpiKnown&&refX==gotX&&refY==gotY;
    reference=reference.convertToFormat(QImage::Format_ARGB32);
    candidate=candidate.convertToFormat(QImage::Format_ARGB32);
    QImage heat(reference.size(),QImage::Format_RGB32);
    std::uint64_t error=0;
    std::uint64_t changed=0;
    int maxDifference=0;
    for(int y=0;y<reference.height();++y) {
        auto const* a=reinterpret_cast<QRgb const*>(reference.constScanLine(y));
        auto const* b=reinterpret_cast<QRgb const*>(candidate.constScanLine(y));
        auto* out=reinterpret_cast<QRgb*>(heat.scanLine(y));
        for(int x=0;x<reference.width();++x) {
            int const dr=std::abs(qRed(a[x])-qRed(b[x]));
            int const dg=std::abs(qGreen(a[x])-qGreen(b[x]));
            int const db=std::abs(qBlue(a[x])-qBlue(b[x]));
            int const da=std::abs(qAlpha(a[x])-qAlpha(b[x]));
            error+=dr+dg+db+da;
            int const peak=std::max({dr,dg,db,da});
            if(peak>8)++changed;
            maxDifference=std::max(maxDifference,peak);
            out[x]=qRgb(std::min(255,dr*3),std::min(255,dg*3),
                        std::min(255,db*3));
        }
    }
    if(difference)*difference=std::move(heat);
    double const pixels=double(reference.width())*reference.height();
    return QJsonObject{
        {"status","compared_not_pixel_identical"},
        {"width",reference.width()},
        {"height",reference.height()},
        {"reference_dpi_x",refX>0?double(refX)*.0254:0.},
        {"reference_dpi_y",refY>0?double(refY)*.0254:0.},
        {"candidate_dpi_x",gotX>0?double(gotX)*.0254:0.},
        {"candidate_dpi_y",gotY>0?double(gotY)*.0254:0.},
        {"dpi_metadata_verified",dpiKnown},
        {"dpi_metadata_equal",dpiMatch},
        {"mean_absolute_rgba_error",double(error)/(pixels*4.)},
        {"changed_pixel_fraction_8bit_threshold",double(changed)/pixels},
        {"max_channel_difference",maxDifference}
    };
}
void saveReport(QString const& path,QJsonObject const& object) {
    QSaveFile file(path);
    auto const bytes=QJsonDocument(object).toJson(QJsonDocument::Indented);
    if(!file.open(QIODevice::WriteOnly)||
       file.write(bytes)!=bytes.size()||!file.commit())
        throw std::runtime_error("Cannot atomically write comparison report");
}
} // namespace
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    try {
        if(app.arguments().contains("--self-test")) {
            QImage a(32,16,QImage::Format_ARGB32);
            QImage b(32,16,QImage::Format_ARGB32);
            a.fill(qRgb(0,0,0));b.fill(qRgb(0,0,0));
            b.setPixel(0,0,qRgb(255,0,0));
            QImage result;
            auto const stats=compare(a,b,&result);
            if(result.size()!=a.size()||
               stats.value("changed_pixel_fraction_8bit_threshold").toDouble()!=
                   1.0/(32.*16.))
                throw std::runtime_error("Pixel-diff self-test failed");
            std::cout<<"Material Editor visual compare self-test: PASS\n";
            return 0;
        }
        auto const arguments=app.arguments();
        if(arguments.size()!=5) {
            std::cerr<<"Usage: material_editor_visual_compare "
                       "UE53.png NorthStar.png difference.png report.json\n";
            return 2;
        }
        QImage diff;
        auto const stats=compare(QImage(arguments[1]),QImage(arguments[2]),&diff);
        if(!diff.save(arguments[3],"PNG"))
            throw std::runtime_error("Cannot write difference PNG");
        saveReport(arguments[4],stats);
        std::cout<<QJsonDocument(stats).toJson(QJsonDocument::Compact)
                         .toStdString()<<"\n";
        return 0;
    }catch(std::exception const& ex) {
        std::cerr<<"Material Editor visual comparison: "<<ex.what()<<"\n";
        return 1;
    }
}
