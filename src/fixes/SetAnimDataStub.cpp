#include "fixes/SetAnimDataStub.h"

#include "CodeWriter.h"

namespace ecf::stale_action {

UInt32 BuildCaptureStub(UInt8* buffer, UInt32 capacity, UInt32 stubAddress, UInt32 handlerAddress) {
	CodeWriter code(buffer, capacity, stubAddress);
	code.PushEbp();
	code.PushEsi();
	code.PushStackValue(0x08);  // the return address, [esp] at the entry
	code.PushStackValue(0x10);  // the new data, [esp+4] at the entry
	code.PushEcx();
	code.CallRelative(handlerAddress);
	code.AddStackPointer(0x14);
	code.ReturnAndPop(4);
	if (code.Overflowed() || code.Size() != kCaptureStubLength) {
		return 0;
	}
	return code.Size();
}

}  // namespace ecf::stale_action
