// C++ on the static runtime: exceptions through frames with destructors, rethrow and a throw from a catch block, the standard containers, strings and streams, and static constructors
#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>
#include <map>
#include <memory>
#include <algorithm>
#include <sstream>
#include <iostream>

struct Tracer
{
	const char* Name;
	explicit Tracer(const char* name) : Name(name) { printf("construct %s\n", Name); }
	~Tracer() { printf("destroy %s\n", Name); }
};

static Tracer s_static("static");

struct Base
{
	virtual ~Base() {}
	virtual std::string Describe() const { return "base"; }
};

struct Derived : Base
{
	std::string Describe() const override { return "derived"; }
};

static void Thrower(int kind)
{
	Tracer tracer("thrower local");
	if (kind == 1)
		throw std::runtime_error("runtime error");
	if (kind == 2)
		throw 42;
	if (kind == 3)
		throw Derived();
	if (kind == 4)
		throw std::string("a string");
}

static void Rethrower()
{
	try
	{
		Thrower(1);
	}
	catch (const std::exception& e)
	{
		printf("rethrowing %s\n", e.what());
		throw;
	}
}

static void Translator()
{
	try
	{
		Thrower(2);
	}
	catch (int value)
	{
		Tracer tracer("catch local");
		throw std::logic_error("translated " + std::to_string(value));
	}
}

int main()
{
	for (int kind = 1; kind <= 4; kind++)
	{
		try
		{
			Thrower(kind);
		}
		catch (const std::exception& e)
		{
			printf("caught exception: %s\n", e.what());
		}
		catch (int value)
		{
			printf("caught int: %d\n", value);
		}
		catch (const Base& base)
		{
			printf("caught object: %s\n", base.Describe().c_str());
		}
		catch (...)
		{
			printf("caught something else\n");
		}
	}

	try
	{
		Rethrower();
	}
	catch (const std::runtime_error& e)
	{
		printf("caught rethrown: %s\n", e.what());
	}

	try
	{
		Translator();
	}
	catch (const std::logic_error& e)
	{
		printf("caught translated: %s\n", e.what());
	}

	try
	{
		std::vector<int> numbers(3);
		numbers.at(10) = 1;
	}
	catch (const std::out_of_range&)
	{
		printf("caught out_of_range\n");
	}

	std::vector<std::string> words = { "pear", "apple", "fig" };
	std::sort(words.begin(), words.end());
	std::map<std::string, int> lengths;
	for (const std::string& word : words)
		lengths[word] = (int)word.size();
	std::ostringstream stream;
	for (const auto& pair : lengths)
		stream << pair.first << "=" << pair.second << " ";
	stream << 3.5 << " " << std::hex << 255;
	std::cout << stream.str() << std::endl;

	std::unique_ptr<Base> object = std::make_unique<Derived>();
	std::cout << "virtual: " << object->Describe() << "\n";
	std::cout.flush();
	return 0;
}
