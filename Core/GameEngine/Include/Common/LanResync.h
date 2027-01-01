// Definitive Edition: Repairs a match that ran out of sync.
// All computers notice the difference in the same logic frame and stop there. The majority decides which state is right,
// one of these computers sends its state to the others, all load it (also the sender, only then they are identical)
// and the match continues. The lockstep of the original game stays as it is.
#pragma once

#include <map>

class NetFileCommandMsg;
class Object;

void LanResync_reset(); ///< a new network match begins
bool LanResync_begin(unsigned int frame, const std::map<Int, UnsignedInt>& checksumsByPlayer); ///< false: cannot be repaired
void LanResync_update(); ///< once per main loop, outside of all other updates
bool LanResync_isActive(); ///< the logic has to wait
bool LanResync_isBusy(); ///< the state is saved or loaded at the moment
bool LanResync_holdDisconnectScreen();
bool LanResync_skipCRCCheck(unsigned int frame); ///< checksums from before the repair are still on their way
bool LanResync_receive(NetFileCommandMsg* msg); ///< true: the message belongs to the repair
bool LanResync_isSameObject(Int id, Object* obj); ///< had this object the same id on this computer before the repair?

// A player comes back into the match, see LanReturn.h. All load the state of the source, also when their own logic frame is another one.
void LanResync_beginReturn(unsigned int frame, Int source, unsigned int absent);
bool LanResync_isSourceLost(); ///< the source of the state has disappeared, a new session is needed
unsigned int LanResync_getLoadedMask(); ///< players who have the state of the source
unsigned int LanResync_getNetworkFrame(); ///< the logic frame the network has to wait for
Int LanResync_getBest(unsigned int players); ///< which of these players has the right state?
