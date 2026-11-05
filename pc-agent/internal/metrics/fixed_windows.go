package metrics

import "golang.org/x/sys/windows"

// isFixedDrive: true for an internal disk. USB sticks, optical drives and network drives are not shown on the device.
func isFixedDrive(mountpoint string) bool {
	root, err := windows.UTF16PtrFromString(mountpoint + `\`)
	if err != nil {
		return false
	}
	return windows.GetDriveType(root) == windows.DRIVE_FIXED
}
