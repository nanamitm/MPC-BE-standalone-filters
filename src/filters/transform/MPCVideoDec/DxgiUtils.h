/*
 * (C) 2022 see Authors.txt
 *
 * This file is part of MPC-BE.
 *
 * MPC-BE is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 3 of the License, or
 * (at your option) any later version.
 *
 * MPC-BE is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

#pragma once

#include <mutex>

// CDXGIFactory1

class CDXGIFactory1
{
public:
	~CDXGIFactory1();

	inline static CDXGIFactory1& GetInstance()
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		if (!m_pInstance) {
			m_pInstance.reset(new CDXGIFactory1());
		}
		return *m_pInstance;
	}

	inline static void AddRefInstance()
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		++m_nRefCount;
	}

	// Explicitly release the singleton while dxgi.dll is still guaranteed to be
	// loaded (from the last filter instance's destructor). Without this,
	// the unique_ptr's static destructor runs during process shutdown, after
	// dxgi.dll may already have unloaded/torn down, crashing on exit.
	inline static void ReleaseInstance()
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		if (m_nRefCount > 0) {
			--m_nRefCount;
		}
		if (m_nRefCount == 0) {
			m_pInstance.reset();
		}
	}

	IDXGIFactory1* GetFactory() const;

protected:
	HMODULE m_hDxgiLib = nullptr;
	CComPtr<IDXGIFactory1> m_pDXGIFactory1;

private:
	CDXGIFactory1();   // Private because singleton
	inline static std::mutex m_mutex;
	inline static std::unique_ptr<CDXGIFactory1> m_pInstance;
	inline static size_t m_nRefCount = 0;
};

////////////////

HRESULT GetDxgiAdapters(std::list<DXGI_ADAPTER_DESC>& dxgi_adapters);
