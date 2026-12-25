// Uses the upstream evdev adapter; keep the pen down along each letter path.
QJsonObject drawLetterPaths(const std::vector<QPolygonF> &paths, const QPointF &offset, const QSize &canvas) {
    size_t total=0;
    for(const auto &path:paths)for(const auto &p:path) {
        QPointF q=p+offset;
        if(!std::isfinite(q.x()) || !std::isfinite(q.y()) || q.x()<0 || q.y()<0 || q.x()>=canvas.width() || q.y()>=canvas.height())
            return failure("outside-page","Letter path extends outside the screen");
        ++total;
    }
    if(paths.empty() || paths.size()>3000 || total>150000)
        return failure("too-complex","Answer has too many pen movements");
    if(!g_inputMutex.tryLock())return failure("busy","Another ink operation is running");
    const std::unique_ptr<QMutex,void(*)(QMutex*)> lock(&g_inputMutex,[](QMutex*m){m->unlock();});
    QString error;
    auto device=openInputDevice({},&error);
    if(!device)return failure("pen-device-unavailable",error);
    struct Lift { InputDevice &device; ~Lift(){penUp(device,nullptr);} } lift{*device};
    // Pen speed is tunable in config.json (ink_step_px, ink_step_us, ink_stroke_us); up to 0.1.0_beta1-r24 the
    // defaults were 2, 1000 and 8000, in 0.1.0_beta2-r1 4, 600 and 1500.
    double stepPx=2.0;unsigned stepUs=600,strokeUs=1500;
    {QFile f("/home/root/.config/reply/config.json");
     if(f.open(QIODevice::ReadOnly)){auto c=QJsonDocument::fromJson(f.readAll()).object();
         stepPx=std::clamp(c.value("ink_step_px").toDouble(2.0),1.0,8.0);
         stepUs=unsigned(std::clamp(c.value("ink_step_us").toInt(600),0,5000));
         strokeUs=unsigned(std::clamp(c.value("ink_stroke_us").toInt(1500),0,20000));}}
    QElapsedTimer drawTimer;drawTimer.start();
    for(const auto &traced:paths) {
        const QPolygonF path=diarySmoothPath(traced,stepPx);
        if(!diaryGuard())return failure("cancelled","Cancelled or page changed; partial ink may remain");
        if(path.isEmpty())continue;
        if(!penUp(*device,&error) || !penDownAt(*device,screenToInput(*device,path.first()+offset,canvas),&error))
            return failure("pen-write-failed",error);
        QThread::usleep(1000);
        QPointF previous=path.first();
        for(int i=1;i<path.size();++i) {
            // Paper Pro's GUI can wait for pen-up while processing a stroke.
            // Calling a blocking GUI guard here deadlocks the producer until
            // the penpoint timeout. Inspect page/viewport only between strokes;
            // cancellation remains atomic and responsive during each segment.
            if(diaryCancellationRequested())return failure("cancelled","Cancelled; partial ink may remain");
            // At most stepPx screen pixels between reports, even for a long segment.
            int steps=std::max(1,int(std::ceil(QLineF(previous,path[i]).length()/stepPx)));
            for(int step=1;step<=steps;++step) {
                if(diaryCancellationRequested())return failure("cancelled","Cancelled; partial ink may remain");
                QPointF p=previous+(path[i]-previous)*(double(step)/steps)+offset;
                if(!movePen(*device,screenToInput(*device,p,canvas),&error))return failure("pen-write-failed",error);
                if(stepUs)QThread::usleep(stepUs);
            }
            previous=path[i];
        }
        if(strokeUs)QThread::usleep(strokeUs);
        if(!penUp(*device,&error))return failure("pen-write-failed",error);
    }
    return QJsonObject{{"ok",true},{"strokes",int(paths.size())},{"points",int(total)},{"elapsedMs",int(drawTimer.elapsed())}};
}
