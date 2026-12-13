#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <ios>
#include <stdexcept>
#include <type_traits>

namespace reverSilly
{
template <class T>
	requires std::is_trivially_copyable_v<T>
struct MemoryRiver
{
	std::filesystem::path path;
	std::fstream file;
	std::size_t size;

	MemoryRiver(const std::filesystem::path &file_name) : path{file_name}
	{
		open();
		file.exceptions(std::ios_base::badbit | std::ios_base::failbit | std::ios_base::eofbit);
		// file.rdbuf()->pubsetbuf(nullptr, 0);
		file.seekp(0, std::ios_base::end);
		size = file.tellp();
		if(size % sizeof(T) != 0)
			throw std::invalid_argument("");
		size /= sizeof(T);
	}

	void append(size_t n, T v)
	{
		file.clear();
		file.seekp(0, std::ios_base::end);
		constexpr size_t batch = std::max<size_t>(1, 4096 / sizeof(T));
		std::array<T, batch> buf;
		buf.fill(v);
		for(size_t i = 0; i < n; i += batch)
			file.write(reinterpret_cast<char const *>(&buf[0]), sizeof(T) * std::min(batch, n - i));
		size += n;
	}

	void open()
	{
		if(!file.is_open())
		{
			file.open(path, std::ios_base::in | std::ios_base::out | std::ios_base::binary);
			if(!file)
			{
				file.clear();
				file.close();
				file.open(path, std::ios_base::out | std::ios_base::binary);
				file.close();
				file.open(path, std::ios_base::in | std::ios_base::out | std::ios_base::binary);
			}
		}
	}

	void resize(std::size_t n)
	{
		file.flush();
		file.close();
		std::filesystem::resize_file(path, n * sizeof(T));
		size = n;
		open();
	}

	void flush()
	{
		file.flush();
	}

	std::size_t push_back(T const &t)
	{
		file.clear();
		file.seekp(0, std::ios_base::end);
		file.write(reinterpret_cast<char const *>(&t), sizeof(T));
		return size++;
	}

	void let(const size_t index, T const &t)
	{
		if(index >= size)
			throw std::out_of_range{""};
		file.clear();
		file.seekp(index * sizeof(T));
		file.write(reinterpret_cast<char const *>(&t), sizeof(T));
	}

	void read(T &t, const std::size_t index)
	{
		if(index >= size)
			throw std::out_of_range{""};
		file.clear();
		file.seekg(index * sizeof(T));
		file.read(reinterpret_cast<char *>(&t), sizeof(T));
	}
	T operator[](std::size_t i)
	{
		T res;
		read(res, i);
		return res;
	}
};
} // namespace reverSilly
