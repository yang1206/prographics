#include <prographics/charts/line/line_chart.h>
#include <QApplication>
#include <QElapsedTimer>
#include <QTimer>
#include <cmath>
#include <iostream>

using ProGraphics::LineChart;

int main(int argc,char** argv) {
    QApplication app(argc,argv);
    const bool bench=app.arguments().contains("--bench");
    const int count=argc>1 ? QString::fromLocal8Bit(argv[1]).toInt() : 4096;
    if (count<2 || count>1048576) return 1;

    LineChart chart;
    chart.resize(1280,960);
    chart.setPanelGrid(4,2);
    chart.setLinkedAxes(Qt::Horizontal);
    chart.setRenderProfilingEnabled(true);
    auto cfg=chart.config();
    cfg.names.x.text="Time";
    cfg.names.x.unit="ms";
    cfg.names.y.unit="mV";
    chart.setConfig(cfg);

    // 两帧交替，生成信号不计入提交耗时。第二帧 CH6 缺失。
    QVector<LineChart::Series> frames[2];
    for (int frame=0;frame<2;++frame) {
        for (int i=0;i<8;++i) {
            LineChart::Series s;
            s.id=s.name=QStringLiteral("CH%1").arg(i+1);
            s.color=QColor::fromHsv((180+43*i)%360,150,255);
            s.xStep=0.001;
            if (bench || !frame || i!=5) {
                s.y.resize(count);
                for (int j=0;j<count;++j)
                    s.y[j]=(i+1)*std::sin((20+i)*double(j)/count+frame);
                s.y[count/2]=2*(i+1);
            }
            frames[frame].append(std::move(s));
        }
    }
    chart.setSeries(frames[0]);
    chart.show();
    if (app.arguments().contains("--verify")) {
        // 仅读回验收帧。与关闭数据层的同一绘图区比较，排除网格、文字和背景。
        app.processEvents();
        if (!chart.isValid()) return 2;
        chart.setHoverEnabled(false);
        const auto capture=[&](bool enabled) {
            auto options=chart.renderOptions();
            options.data=enabled;
            chart.setRenderOptions(options);
            return chart.grabFramebuffer();
        };
        const auto verify=[&](int missing) {
            const auto base=capture(false),wave=capture(true);
            if (base.isNull() || wave.isNull()) return false;
            for (int i=0;i<8;++i) {
                const auto r=chart.panelPlotRect(i).adjusted(2,2,-2,-2);
                const auto d=chart.devicePixelRatioF();
                const QRect pixels=QRectF(r.topLeft()*d,r.size()*d).toRect();
                if ((base.copy(pixels)==wave.copy(pixels))!=(i==missing)) {
                    std::cerr<<"Unexpected pixels in panel "<<i<<std::endl;
                    return false;
                }
            }
            return true;
        };
        if (!verify(-1)) return 3;
        chart.setSeries(frames[1]);
        if (!verify(5)) return 4;
        const auto before=chart.dataUploadCount();
        chart.setPanelRange(0,{0,count*0.0008},{-2,2});
        chart.setTimeCursor(0.1);
        chart.grabFramebuffer();
        if (chart.dataUploadCount()!=before) return 5;
        std::cout<<"Verified "<<count<<" samples, DPR "<<chart.devicePixelRatioF()<<std::endl;
        return 0;
    }
    QTimer timer;
    QElapsedTimer elapsed;
    qint64 submitNs=0;
    quint64 uploads=0;
    int n=0;
    QObject::connect(&timer,&QTimer::timeout,&chart,[&] {
        if (!n) {
            chart.resetRenderDiagnostics();
            uploads=chart.dataUploadCount();
            elapsed.start();
        }
        if (bench && n==90) {
            const auto& d=chart.renderDiagnostics();
            std::cout<<"samples="<<count<<" dpr="<<chart.devicePixelRatioF()
                     <<" frames="<<d.frames<<" uploads="<<chart.dataUploadCount()-uploads
                     <<" submit_ms="<<submitNs/1e6/n
                     <<" paint_cpu_ms="<<d.frameCpuNs/1e6/std::max<quint64>(1,d.frames)
                     <<" interval_ms="<<elapsed.elapsed()/double(n)<<std::endl;
            app.exit(chart.isValid() && d.frames ? 0 : 2);
            return;
        }
        QElapsedTimer submit;
        submit.start();
        chart.setSeries(frames[bench ? n%2 : (n/30)%2]);
        submitNs+=submit.nsecsElapsed();
        ++n;
    });
    timer.start(33);
    return app.exec();
}
