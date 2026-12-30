// Stand-in with the names CollarModule uses (meshtastic/firmware develop, checked 2026-12-14).
#pragma once
class RadioInterface
{
  public:
    static RadioInterface *active;
    virtual bool canSleep(bool deepSleep) { (void)deepSleep; return true; }
    virtual bool sleep() { return true; }
    virtual ~RadioInterface() {}
};
class RadioLibInterface : public RadioInterface
{
  public:
    virtual void startReceive() {}
};
