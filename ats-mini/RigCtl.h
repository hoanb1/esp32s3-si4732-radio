#ifndef RIGCTL_H
#define RIGCTL_H

//
// PC control: a Hamlib rigctld-compatible TCP server (rig model 2, "NET rigctl"), one client
// at a time, switched by the "rigctl" option (off by default). The AsyncTCP task only collects
// the bytes; commands run and replies are sent from loop().
//
#define RIGCTL_PORT 4532

void rigCtlTick();        // loop task: starts or stops the server and runs the received commands
void rigCtlStop();        // loop task: stop listening and drop the client
bool rigCtlConnected();

#endif // RIGCTL_H
