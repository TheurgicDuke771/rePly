// Included inside diary.cpp's anonymous namespace, after its state helpers.
// Answers are started only by the toolbar wand (diary_start); there is no pen monitor or zigzag auto-send.
std::atomic<bool> drawingInk{false};
std::atomic<unsigned long> gestureGeneration{0};
std::atomic<bool> continuedWriting{false};
std::atomic<qint64> syntheticInkUntil{0};
