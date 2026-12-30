#pragma once
namespace concurrency {
class OSThread {
  public:
    OSThread(const char *) {}
    void setIntervalFromNow(unsigned long) {}
  protected:
    virtual int32_t runOnce() = 0;
};
}
