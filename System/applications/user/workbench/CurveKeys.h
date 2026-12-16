#pragma once
#include "PlotSession.h"
#include "AlgebraKeys.h"
namespace track {
struct Navigator {
    Session plot;
    Status status;
    bool area;
    void init(unsigned w,unsigned h,Span t) {
        plot.init(w,h,t);area=false;status=Status::OK;
    }
    template<class Driver> workbook::Task press(Driver &src,workbook::Key key,bool shift) {
        using workbook::Key;
        using workbook::Task;
        auto &w=plot;
        status=Status::OK;
        if (!w.ready || key==Key::First) return Task::Input;
        if (key==Key::Back) {
            if (w.page==Page::Chart) return Task::Input;
            w.back();return Task::Idle;
        }
        const bool enter=key==Key::Enter || key==Key::Fifth;
        const bool prior=key==Key::Left || key==Key::Up;
        const bool arrow=prior || key==Key::Right || key==Key::Down;
        if (w.picking()) {
            if (enter || key==Key::Third) status=w.box(src);
            else if (arrow) {
                const int by=shift?1:6;
                status=w.move(src,key==Key::Left?-by:key==Key::Right?by:0,
                                 key==Key::Up?-by:key==Key::Down?by:0);
            }
        } else if (w.page==Page::Info) {
            if (key==Key::Fourth || arrow) {
                if (w.totals.closed) area=!area;
            } else if (enter) return Task::Copy;
            else if (key==Key::Second) w.back();
        } else if (key==Key::Plus || key==Key::Minus)
            status=w.zoom(src,key==Key::Plus?.5:2.);
        else if (key==Key::Third) status=w.box(src);
        else if (w.page==Page::Trace) {
            if (key==Key::Second) w.back();
            else if (key==Key::Fourth) status=w.direction(src);
            else if (enter) return w.hasPoint?Task::Copy:Task::Refused;
            else if (arrow) {
                const int by=key==Key::Up || key==Key::Down?32:shift?8:1;
                status=w.step(src,prior?-by:by);
            }
        } else if (key==Key::Second || key==Key::Enter) status=w.step(src,0);
        else if (key==Key::Fourth) {
            status=w.summary(src);area=false;
        } else if (key==Key::Fifth) {
            if (shift) status=w.build(src,w.view,Detail((unsigned(w.quality)+1)%3));
            else status=w.fit(src);
        } else if (arrow) {
            const int by=shift?32:10;
            status=w.move(src,key==Key::Left?-by:key==Key::Right?by:0,
                             key==Key::Up?-by:key==Key::Down?by:0);
        }
        return w.ready?Task::Idle:Task::Input;
    }
};
} // namespace track
