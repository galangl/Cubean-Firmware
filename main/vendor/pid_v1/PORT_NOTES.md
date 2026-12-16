# PID_v1 1.2.1 ESP-IDF port

Brett Beauregard, MIT license as declared in upstream README/source. Exact upstream blob IDs and source URLs are recorded in UPSTREAM.txt. Original copyright/license notices are retained.

Compute, gain scaling, output limits, initialization and mode logic are unchanged. The only source changes select the local Arduino.h clock bridge, use a relative header include, and add Rebind to repair input/output/target pointers when a Core value is copied in a host test. No Arduino framework is required. The clock is supplied by Cubean under its control mutex. Cubean applies its existing heat ceiling and slew limiter to the resulting demand.
