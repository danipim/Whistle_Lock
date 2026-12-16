# Whistle_Lock
OS Project - Expansion of Tone Detector project.


Origin: this project extends the baseline pitch detector provided by the SENG3400 course kit. Expansion work (RTX5 port, note matching, learn mode) begins after the baseline commit.

Event Queue
I chose a queue depth of 8 for the event queue, the waiting line of messages that FftTask and the timers send to LogicTask. FftTask can send a note message only after a note is held for 256 ms, and LogicTask takes each message out of the queue right away, so only a few messages will ever be waiting at once. A depth of 8 gives extra room in case a few messages arrive close together.