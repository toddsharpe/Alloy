using Alloy.Kernel.Ob;

namespace Alloy.Kernel.Io
{
	// The null device: what is written to it is taken and gone, a read finds its end, it has no size and any place in it is as good as another. A handle to it stands for a stream a program is to have and nobody is to see, and is passed to a child like any other
	internal sealed class KNull : KObject
	{
		// Nothing is ever waited for
		public override bool IsSignaled => true;
	}
}
