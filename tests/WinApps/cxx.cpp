// The C++ standard library from Microsoft's own DLLs (msvcp140, vcruntime140): streams, strings, containers, exceptions thrown in one module and caught in another, run-time types, threads, locks, futures, clocks and the file system
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <future>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <typeinfo>
#include <vector>

namespace fs = std::filesystem;

struct Shape
{
	virtual ~Shape() { std::cout << "~Shape "; }
	virtual double Area() const = 0;
};

struct Square : Shape
{
	double Side;
	explicit Square(double side) : Side(side) {}
	~Square() override { std::cout << "~Square "; }
	double Area() const override { return Side * Side; }
};

struct Circle : Shape
{
	double Radius;
	explicit Circle(double radius) : Radius(radius) {}
	double Area() const override { return 3.25 * Radius * Radius; }
};

struct Failure : std::runtime_error
{
	int Code;
	Failure(const std::string& what, int code) : std::runtime_error(what), Code(code) {}
};

static void Streams()
{
	std::cout << "streams: " << std::setw(6) << std::setfill('*') << 42 << ' ' << std::hex << std::showbase << 255 << std::dec << ' ' << std::fixed << std::setprecision(3) << 3.14159 << ' ' << std::boolalpha << true << ' ' << std::scientific << 12345.678 << std::defaultfloat << ' ' << 1e-7 << '\n';
	std::ostringstream out;
	out << std::left << std::setw(8) << "left" << '|' << std::right << std::setw(8) << "right" << '|' << std::internal << std::setw(8) << -17 << '|';
	std::cout << out.str() << ' ' << out.str().size() << '\n';
	std::istringstream in("12 3.5 word 0x1f rest of the line");
	int whole = 0, hex = 0;
	double real = 0;
	std::string word, rest;
	in >> whole >> real >> word >> std::hex >> hex;
	std::getline(in, rest);
	std::cout << whole << ' ' << real << ' ' << word << ' ' << hex << " [" << rest << "] " << in.eof() << '\n';
	std::cout << std::to_string(123456789012345LL) << ' ' << std::to_string(2.5) << ' ' << std::stoi("  -42abc") << ' ' << std::stod("1e3") << ' ' << std::stoul("ff", nullptr, 16) << '\n';
	std::wostringstream wide;
	wide << L"wide " << 7 << L' ' << 1.5;
	std::wstring text = wide.str();
	std::cout << text.size() << ' ' << std::string(text.begin(), text.end()) << '\n';
	std::tm when = {};
	when.tm_year = 126;
	when.tm_mon = 1;
	when.tm_mday = 15;
	when.tm_hour = 13;
	when.tm_min = 7;
	when.tm_sec = 9;
	when.tm_wday = 0;
	when.tm_yday = 45;
	std::cout << std::put_time(&when, "%Y-%m-%d %H:%M:%S %A %B %j") << '\n';
}

static void Containers()
{
	std::vector<int> numbers = { 5, 3, 9, 1, 7, 3 };
	std::sort(numbers.begin(), numbers.end(), std::greater<int>());
	numbers.erase(std::unique(numbers.begin(), numbers.end()), numbers.end());
	std::cout << "containers:";
	for (int number : numbers)
		std::cout << ' ' << number;
	std::cout << " sum " << std::accumulate(numbers.begin(), numbers.end(), 0) << '\n';
	std::map<std::string, int> counts;
	std::istringstream words("the quick brown fox jumps over the lazy dog the end");
	for (std::string word; words >> word;)
		counts[word]++;
	for (const auto& [word, count] : counts)
		if (count > 1 || word.size() == 5)
			std::cout << word << '=' << count << ' ';
	std::cout << counts.size() << '\n';
	auto shared = std::make_shared<std::string>("shared");
	std::weak_ptr<std::string> weak = shared;
	std::function<size_t(const std::string&)> length = [copy = shared](const std::string& more) { return copy->size() + more.size(); };
	std::cout << length(" text") << ' ' << shared.use_count() << ' ';
	length = nullptr;
	shared.reset();
	std::cout << weak.expired() << '\n';
	{
		std::vector<std::unique_ptr<Shape>> shapes;
		shapes.push_back(std::make_unique<Square>(2));
		shapes.push_back(std::make_unique<Circle>(2));
		for (const auto& shape : shapes)
			std::cout << typeid(*shape).name() << ' ' << shape->Area() << ' ' << (dynamic_cast<Square*>(shape.get()) != nullptr) << ' ';
	}
	std::cout << '\n';
}

static void Exceptions()
{
	std::vector<int> three(3);
	try
	{
		three.at(7) = 1;
	}
	catch (const std::out_of_range& e)
	{
		std::cout << "exceptions: out_of_range " << e.what() << '\n';
	}
	try
	{
		std::stoi("not a number");
	}
	catch (const std::logic_error& e)
	{
		std::cout << typeid(e).name() << ' ' << e.what() << '\n';
	}
	try
	{
		Circle circle(1);
		Shape& shape = circle;
		dynamic_cast<Square&>(shape);
	}
	catch (const std::bad_cast& e)
	{
		std::cout << "bad_cast " << e.what() << '\n';
	}
	std::exception_ptr saved;
	try
	{
		try
		{
			Square square(3);
			throw Failure("first failure", 7);
		}
		catch (const Failure& e)
		{
			std::cout << "caught " << e.what() << ' ' << e.Code << ", ";
			saved = std::current_exception();
			std::throw_with_nested(std::runtime_error("second failure"));
		}
	}
	catch (const std::exception& e)
	{
		std::cout << e.what();
		try
		{
			std::rethrow_if_nested(e);
		}
		catch (const Failure& inner)
		{
			std::cout << " <- " << inner.what();
		}
		std::cout << '\n';
	}
	try
	{
		std::rethrow_exception(saved);
	}
	catch (const std::runtime_error& e)
	{
		std::cout << "again " << e.what() << ' ' << std::uncaught_exceptions() << '\n';
	}
	try
	{
		std::string huge;
		huge.reserve(huge.max_size() + 1);
	}
	catch (const std::length_error& e)
	{
		std::cout << "length_error " << e.what() << '\n';
	}
	try
	{
		std::vector<char> enormous(static_cast<size_t>(1) << 46);
		std::cout << "allocated " << enormous.size() << '\n';
	}
	catch (const std::bad_alloc& e)
	{
		std::cout << "bad_alloc " << e.what() << '\n';
	}
}

static thread_local int t_counter = 10;

static void Threads()
{
	std::mutex lock;
	std::condition_variable ready;
	std::atomic<int> atomic{ 0 };
	std::once_flag once;
	int guarded = 0, initialized = 0, turn = 0;
	std::vector<std::thread> threads;
	for (int id = 0; id < 4; id++)
	{
		threads.emplace_back([&, id]
		{
			std::call_once(once, [&] { initialized++; });
			for (int i = 0; i < 10000; i++)
			{
				atomic++;
				std::lock_guard<std::mutex> hold(lock);
				guarded++;
			}
			t_counter += id;
			std::unique_lock<std::mutex> hold(lock);
			ready.wait(hold, [&] { return turn == id; });
			std::cout << (id == 0 ? "threads: " : " ") << id << ':' << t_counter;
			turn++;
			ready.notify_all();
		});
	}
	for (std::thread& thread : threads)
		thread.join();
	std::cout << " | " << atomic << ' ' << guarded << ' ' << initialized << ' ' << t_counter << '\n';

	std::future<int> answer = std::async(std::launch::async, [] { return 6 * 7; });
	std::promise<std::string> promise;
	std::future<std::string> told = promise.get_future();
	std::thread teller([&promise] { promise.set_value("kept"); });
	std::future<int> failing = std::async(std::launch::async, []() -> int { throw Failure("from another thread", 3); });
	std::cout << "futures: " << answer.get() << ' ' << told.get() << ' ';
	teller.join();
	try
	{
		failing.get();
	}
	catch (const Failure& e)
	{
		std::cout << e.what() << ' ' << e.Code;
	}
	auto before = std::chrono::steady_clock::now();
	std::this_thread::sleep_for(std::chrono::milliseconds(30));
	auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - before).count();
	std::timed_mutex timed;
	timed.lock();
	bool taken = std::async(std::launch::async, [&timed] { return timed.try_lock_for(std::chrono::milliseconds(20)); }).get();
	timed.unlock();
	std::cout << " | slept " << (elapsed >= 25 && elapsed < 5000) << " timed out " << !taken << " after 2025 " << (std::chrono::system_clock::now().time_since_epoch() > std::chrono::hours(24 * 365 * 55)) << '\n';
}

static void Files()
{
	std::error_code error;
	fs::path root = "cxx_tmp";
	fs::remove_all(root, error);
	std::cout << "files: created " << fs::create_directories(root / "a" / "b") << ' ' << fs::create_directory(root / "a") << ' ' << fs::is_directory(root / "a" / "b") << ' ' << fs::exists(root / "missing") << '\n';
	{
		std::ofstream out(root / "a" / "numbers.txt");
		for (int i = 1; i <= 5; i++)
			out << i * i << '\n';
		out << "last line without an end";
		std::ofstream(root / "zeta.bin", std::ios::binary).write("\0\1\2\3\r\n\4", 7);
		std::ofstream(root / "alpha.txt") << "alpha";
	}
	std::ifstream in(root / "a" / "numbers.txt");
	int total = 0, lines = 0;
	std::string line;
	while (std::getline(in, line))
	{
		lines++;
		total += std::atoi(line.c_str());
	}
	in.close();
	std::cout << lines << " lines, total " << total << ", last [" << line << "], size " << fs::file_size(root / "a" / "numbers.txt") << ' ' << fs::file_size(root / "zeta.bin") << '\n';
	std::fstream both(root / "zeta.bin", std::ios::in | std::ios::out | std::ios::binary);
	both.seekg(-3, std::ios::end);
	char bytes[3] = {};
	both.read(bytes, 3);
	both.seekp(1);
	both.put('X');
	both.seekg(0);
	std::cout << int(bytes[0]) << ' ' << int(bytes[1]) << ' ' << int(bytes[2]) << ' ' << both.get() << ' ' << char(both.get()) << ' ' << both.tellg() << '\n';
	both.close();

	std::vector<std::string> names;
	for (const fs::directory_entry& entry : fs::directory_iterator(root))
		names.push_back(entry.path().filename().string() + (entry.is_directory() ? "/" : entry.is_regular_file() ? "" : "?"));
	std::sort(names.begin(), names.end());
	for (const std::string& name : names)
		std::cout << name << ' ';
	size_t deep = 0;
	for (const fs::directory_entry& entry : fs::recursive_directory_iterator(root))
		deep += entry.path().filename().string().size();
	std::cout << deep << '\n';

	fs::rename(root / "alpha.txt", root / "a" / "b" / "beta.txt");
	bool copied = fs::copy_file(root / "zeta.bin", root / "copy.bin");
	bool again = fs::copy_file(root / "zeta.bin", root / "copy.bin", fs::copy_options::skip_existing);
	bool refused = false;
	try
	{
		fs::copy_file(root / "zeta.bin", root / "copy.bin");
	}
	catch (const fs::filesystem_error& e)
	{
		refused = e.code() == std::errc::file_exists;
	}
	std::cout << fs::exists(root / "alpha.txt") << ' ' << fs::file_size(root / "a" / "b" / "beta.txt") << ' ' << copied << ' ' << again << ' ' << refused << ' ' << fs::file_size(root / "copy.bin") << ' ' << fs::is_empty(root / "a" / "b") << '\n';
	fs::path full = fs::absolute(root / "a" / ".." / "copy.bin");
	fs::path where = fs::current_path();
	std::cout << full.is_absolute() << ' ' << (full.lexically_normal() == where / "cxx_tmp" / "copy.bin") << ' ' << full.filename().string() << ' ' << full.extension().string() << ' ' << full.stem().string() << ' ' << (root / "a" / "b").parent_path().generic_string() << ' ' << fs::equivalent(root / "a" / ".." / "copy.bin", root / "copy.bin") << '\n';
	fs::file_size(root / "missing", error);
	std::cout << (error == std::errc::no_such_file_or_directory) << ' ' << fs::remove(root / "copy.bin") << ' ' << fs::remove(root / "copy.bin") << ' ' << fs::remove_all(root) << ' ' << fs::exists(root) << '\n';
}

int main()
{
	void (*sections[])() = { Streams, Containers, Exceptions, Threads, Files };
	for (auto section : sections)
	{
		try
		{
			section();
		}
		catch (const std::exception& e)
		{
			std::cout << "unexpected " << typeid(e).name() << ' ' << e.what() << std::endl;
		}
		std::cout.flush();
	}
	std::cerr << "to cerr" << std::endl;
	std::clog << "to clog\n";
	return 0;
}
