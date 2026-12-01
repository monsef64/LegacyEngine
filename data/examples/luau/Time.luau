function onStart()
    Debug.log(Time.getDateTimeStringFromSystem()) -- local wall clock
    Debug.log(Time.getDateTimeStringFromSystem(true, true)) -- UTC, space separator
    local date = Time.getDateDictFromSystem()
    local clock = Time.getTimeDictFromSystem()
    print(date.year, date.month, date.day, date.weekday)
    print(clock.hour, clock.minute, clock.second)
    print(Time.getTimeZoneFromSystem().name)
    print(Time.getOffsetStringFromOffsetMinutes(60)) -- +01:00
    local timestamp = Time.getUnixTimeFromDateTime({year=2024,month=2,day=29,hour=12})
    print(Time.getDateTimeStringFromUnixTime(timestamp)) -- 2024-02-29T12:00:00
    print(Time.getUnixTimeFromDateTimeString("1970-01-01T00:00:00Z")) -- 0
    print(Time.getTicksMsec(), Time.getTicksUsec()) -- monotonic process ticks
end
