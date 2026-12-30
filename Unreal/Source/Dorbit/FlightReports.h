#pragma once

namespace FlightReports
{
enum class Notice { None, Saved, Unsaved };
void Begin();
Notice Pending();
void Dismiss();
}
